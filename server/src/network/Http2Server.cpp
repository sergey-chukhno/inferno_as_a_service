#include "../../include/network/Http2Server.hpp"

#include <cstdio>
#include <cstring>
#include <algorithm>
#include <cstdint>

#include <nghttp2/nghttp2.h>
#include <openssl/ssl.h>
#include <openssl/err.h>
#include <openssl/rand.h>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#define SOCKET_CLOSE(fd) ::closesocket(fd)
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#define SOCKET_CLOSE(fd) ::close(fd)
#endif

#include "../../../common/include/CryptoContext.hpp"

namespace inferno {

static const char* SERVER_CERT = "server.crt";
static const char* SERVER_KEY  = "server.key";

static int alpn_select_cb(SSL* /*ssl*/, const unsigned char** out,
                           unsigned char* outlen, const unsigned char* in,
                           unsigned int inlen, void* /*arg*/) {
    for (unsigned int i = 0; i + 1 < inlen; ) {
        unsigned int proto_len = in[i];
        if (i + 1 + proto_len > inlen) break;
        if (proto_len == 2 && in[i + 1] == 'h' && in[i + 2] == '2') {
            *out = in + i + 1;
            *outlen = 2;
            return SSL_TLSEXT_ERR_OK;
        }
        i += 1 + proto_len;
    }
    return SSL_TLSEXT_ERR_NOACK;
}

int Http2Server::onBeginHeaders(nghttp2_session* /*session*/,
                                 const nghttp2_frame* frame,
                                 void* user_data) {
    auto* self = static_cast<HttpClient*>(user_data);
    if (!self) return 0;
    if (frame->hd.type == NGHTTP2_HEADERS &&
        frame->headers.cat == NGHTTP2_HCAT_REQUEST) {
        self->last_stream_id = frame->hd.stream_id;
    }
    return 0;
}

int Http2Server::onFrameRecv(nghttp2_session* session,
                              const nghttp2_frame* frame,
                              void* user_data) {
    auto* self = static_cast<HttpClient*>(user_data);
    if (!self) return 0;
    if (frame->hd.type == NGHTTP2_SETTINGS &&
        !(frame->hd.flags & NGHTTP2_FLAG_ACK)) {
        nghttp2_submit_settings(session, NGHTTP2_FLAG_ACK, nullptr, 0);
    }
    return 0;
}

int Http2Server::onDataChunkRecv(nghttp2_session* /*session*/,
                                  uint8_t /*flags*/, int32_t /*stream_id*/,
                                  const uint8_t* data, size_t len,
                                  void* user_data) {
    auto* self = static_cast<HttpClient*>(user_data);
    if (!self || !data || len == 0) return 0;
    if (self->recv_buf.size() > 1024 * 1024) return 0;
    self->recv_buf.insert(self->recv_buf.end(), data, data + len);
    return 0;
}

ssize_t Http2Server::onSendCallback(nghttp2_session* /*session*/,
                                     const uint8_t* data, size_t len,
                                     int /*flags*/, void* user_data) {
    auto* self = static_cast<HttpClient*>(user_data);
    if (!self || !self->ssl) return -1;
    self->send_buf.insert(self->send_buf.end(), data, data + len);
    return static_cast<ssize_t>(len);
}

Http2Server::Http2Server()
    : m_listen_fd(-1), m_running(false), m_ctx(nullptr), m_next_client_id(1) {}

Http2Server::~Http2Server() { stop(); }

bool Http2Server::setNonBlocking(int fd) {
#ifdef _WIN32
    u_long mode = 1;
    return ::ioctlsocket(static_cast<SOCKET>(fd), FIONBIO, &mode) == 0;
#else
    int flags = ::fcntl(fd, F_GETFL, 0);
    return flags >= 0 && ::fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
#endif
}

bool Http2Server::setupTls() {
    m_ctx = SSL_CTX_new(TLS_server_method());
    if (!m_ctx) return false;

    if (SSL_CTX_use_certificate_file(m_ctx, SERVER_CERT, SSL_FILETYPE_PEM) != 1) {
        std::fprintf(stderr, "[Http2Server] Failed to load cert: %s\n", SERVER_CERT);
        return false;
    }
    if (SSL_CTX_use_PrivateKey_file(m_ctx, SERVER_KEY, SSL_FILETYPE_PEM) != 1) {
        std::fprintf(stderr, "[Http2Server] Failed to load key: %s\n", SERVER_KEY);
        return false;
    }

    SSL_CTX_set_min_proto_version(m_ctx, TLS1_3_VERSION);
    SSL_CTX_set_max_proto_version(m_ctx, TLS1_3_VERSION);
    SSL_CTX_set_alpn_select_cb(m_ctx, alpn_select_cb, nullptr);
    return true;
}

bool Http2Server::start(uint16_t port, DataCallback on_data, DisconnectCallback on_disconnect) {
    if (m_running) stop();
    m_on_data = std::move(on_data);
    m_on_disconnect = std::move(on_disconnect);
    if (!setupTls()) return false;

    m_listen_fd = static_cast<int>(::socket(AF_INET, SOCK_STREAM, 0));
    if (m_listen_fd < 0) return false;

    int opt = 1;
    ::setsockopt(m_listen_fd, SOL_SOCKET, SO_REUSEADDR,
                 reinterpret_cast<const char*>(&opt), sizeof(opt));

    struct sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(port);

    if (::bind(m_listen_fd, reinterpret_cast<struct sockaddr*>(&addr),
               sizeof(addr)) < 0) {
        SOCKET_CLOSE(m_listen_fd); m_listen_fd = -1;
        return false;
    }
    if (::listen(m_listen_fd, SOMAXCONN) < 0) {
        SOCKET_CLOSE(m_listen_fd); m_listen_fd = -1;
        return false;
    }

    setNonBlocking(m_listen_fd);
    m_running = true;
    std::printf("[Http2Server] Listening on port %u (HTTP/2 over TLS)\n", port);
    return true;
}

void Http2Server::stop() {
    m_running = false;
    for (auto& client : m_clients) {
        if (client.session) nghttp2_session_del(client.session);
        if (client.callbacks) nghttp2_session_callbacks_del(client.callbacks);
        if (client.ssl) { SSL_shutdown(client.ssl); SSL_free(client.ssl); }
        if (client.fd >= 0) SOCKET_CLOSE(client.fd);
    }
    m_clients.clear();
    if (m_listen_fd >= 0) { SOCKET_CLOSE(m_listen_fd); m_listen_fd = -1; }
    if (m_ctx) { SSL_CTX_free(m_ctx); m_ctx = nullptr; }
}

bool Http2Server::isRunning() const { return m_running; }

void Http2Server::acceptNewClient() {
    struct sockaddr_in client_addr{};
#ifdef _WIN32
    int addr_len = sizeof(client_addr);
#else
    socklen_t addr_len = sizeof(client_addr);
#endif
    int fd = static_cast<int>(::accept(m_listen_fd,
                             reinterpret_cast<struct sockaddr*>(&client_addr),
                             &addr_len));
    if (fd < 0) return;

    setNonBlocking(fd);

    SSL* ssl = SSL_new(m_ctx);
    if (!ssl) { SOCKET_CLOSE(fd); return; }
    SSL_set_fd(ssl, fd);

    HttpClient client;
    std::memset(&client, 0, sizeof(client));
    client.id = m_next_client_id++;
    client.ssl = ssl;
    client.fd = fd;
    client.last_stream_id = 1;
    m_clients.push_back(std::move(client));
}

void Http2Server::pollClient(HttpClient& client) {
    if (!client.handshake_done) {
        trySslAccept(client);
        return;
    }
    trySslRead(client);
    trySslWrite(client);
}

bool Http2Server::trySslAccept(HttpClient& client) {
    if (client.handshake_done) return true;
    int ret = SSL_accept(client.ssl);
    if (ret == 1) {
        client.handshake_done = true;
        std::printf("[Http2Server] Client %d: TLS handshake complete\n", client.id);

        nghttp2_session_callbacks_new(&client.callbacks);
        nghttp2_session_callbacks_set_on_begin_headers_callback(client.callbacks, onBeginHeaders);
        nghttp2_session_callbacks_set_on_frame_recv_callback(client.callbacks, onFrameRecv);
        nghttp2_session_callbacks_set_on_data_chunk_recv_callback(client.callbacks, onDataChunkRecv);
        nghttp2_session_callbacks_set_send_callback(client.callbacks, onSendCallback);

        int rv = nghttp2_session_server_new(&client.session, client.callbacks, &client);
        if (rv != 0) {
            closeClient(findClientIt(client));
            return false;
        }

        nghttp2_settings_entry settings[] = {
            {NGHTTP2_SETTINGS_MAX_CONCURRENT_STREAMS, 1000},
            {NGHTTP2_SETTINGS_INITIAL_WINDOW_SIZE, 6291456},
        };
        nghttp2_submit_settings(client.session, NGHTTP2_FLAG_NONE, settings, 2);
        nghttp2_session_send(client.session);
        trySslWrite(client);
        return true;
    }
    int err = SSL_get_error(client.ssl, ret);
    if (err != SSL_ERROR_WANT_READ && err != SSL_ERROR_WANT_WRITE) {
        closeClient(findClientIt(client));
    }
    return false;
}

bool Http2Server::trySslRead(HttpClient& client) {
    if (!client.handshake_done) return false;
    uint8_t buf[4096];
    ERR_clear_error();
    int nread = SSL_read(client.ssl, buf, static_cast<int>(sizeof(buf)));
    if (nread > 0) {
        std::fprintf(stderr, "[Http2Server] trySslRead client=%d nread=%d recv_buf_before=%zu\n",
                     client.id, nread, client.recv_buf.size());
        nghttp2_session_mem_recv(client.session, buf, static_cast<size_t>(nread));
        nghttp2_session_send(client.session);
        trySslWrite(client);
        std::fprintf(stderr, "[Http2Server] trySslRead client=%d recv_buf_after=%zu\n",
                     client.id, client.recv_buf.size());
        if (!client.recv_buf.empty()) {
    std::fflush(stderr);
            std::fprintf(stderr, "[Http2Server] CALLING m_on_data client=%d size=%zu\n",
                         client.id, client.recv_buf.size());
            std::fflush(stderr);
            if (m_on_data) {
                m_on_data(client.id, client.recv_buf.data(), client.recv_buf.size());
            } else {
                std::fprintf(stderr, "[Http2Server] m_on_data is NULL!\n");
            }
            client.recv_buf.clear();
        } else {
            std::fprintf(stderr, "[Http2Server] recv_buf empty for client=%d\n", client.id);
        }
        return true;
    }
    if (nread == 0) {
        closeClient(findClientIt(client));
        return false;
    }
    int err = SSL_get_error(client.ssl, nread);
    if (err != SSL_ERROR_WANT_READ && err != SSL_ERROR_WANT_WRITE) {
        closeClient(findClientIt(client));
    }
    return false;
}

bool Http2Server::trySslWrite(HttpClient& client) {
    if (!client.handshake_done || client.send_buf.empty()) return false;
    int written = SSL_write(client.ssl, client.send_buf.data(),
                            static_cast<int>(client.send_buf.size()));
    if (written > 0) {
        client.send_buf.erase(client.send_buf.begin(),
                              client.send_buf.begin() + written);
        return true;
    }
    int err = SSL_get_error(client.ssl, written);
    if (err != SSL_ERROR_WANT_READ && err != SSL_ERROR_WANT_WRITE) {
        closeClient(findClientIt(client));
    }
    return false;
}

void Http2Server::poll() {
    if (!m_running) return;

    acceptNewClient();

    for (auto it = m_clients.begin(); it != m_clients.end(); ) {
        auto next = std::next(it);
        pollClient(*it);
        it = next;
    }
}

int Http2Server::sendResponse(int client_id, const uint8_t* data, size_t len) {
    for (auto& client : m_clients) {
        if (client.id != client_id) continue;
        if (!client.session || !client.ssl) return -1;

        int32_t stream_id = client.last_stream_id;
        if (stream_id <= 0) stream_id = 1;

        nghttp2_nv headers[] = {
            {(uint8_t*)":status", (uint8_t*)"200", 7, 3, NGHTTP2_NV_FLAG_NONE},
        };

        nghttp2_data_provider provider{};
        nghttp2_data_provider* provider_ptr = nullptr;
        if (data && len > 0) {
            client.pending_response.assign(data, data + len);
            provider.source.ptr = &client.pending_response;
            provider.read_callback = [](nghttp2_session* /*session*/,
                                         int32_t /*stream_id*/,
                                         uint8_t* buf, size_t length,
                                         uint32_t* data_flags,
                                         nghttp2_data_source* source,
                                         void* /*user_data*/) -> ssize_t {
                auto* vec = static_cast<std::vector<uint8_t>*>(source->ptr);
                if (!vec || vec->empty()) {
                    *data_flags = NGHTTP2_DATA_FLAG_EOF;
                    return 0;
                }
                size_t to_copy = std::min(length, vec->size());
                std::memcpy(buf, vec->data(), to_copy);
                vec->erase(vec->begin(), vec->begin() + to_copy);
                if (vec->empty()) {
                    *data_flags = NGHTTP2_DATA_FLAG_EOF;
                }
                return static_cast<ssize_t>(to_copy);
            };
            provider_ptr = &provider;
        }

        int rv = nghttp2_submit_response(client.session, stream_id, headers, 1, provider_ptr);
        if (rv != 0) return -1;

        rv = nghttp2_session_send(client.session);
        if (rv != 0) return -1;

        trySslWrite(client);
        return static_cast<int>(len);
    }
    return -1;
}

std::list<HttpClient>::iterator Http2Server::findClientIt(HttpClient& client) {
    for (auto it = m_clients.begin(); it != m_clients.end(); ++it) {
        if (&(*it) == &client) return it;
    }
    return m_clients.end();
}

void Http2Server::closeClient(std::list<HttpClient>::iterator it) {
    auto& client = *it;
    int cid = client.id;
    std::printf("[Http2Server] Client %d disconnected\n", cid);
    if (client.session) nghttp2_session_del(client.session);
    if (client.callbacks) nghttp2_session_callbacks_del(client.callbacks);
    if (client.ssl) { SSL_shutdown(client.ssl); SSL_free(client.ssl); }
    if (client.fd >= 0) SOCKET_CLOSE(client.fd);
    m_clients.erase(it);
    if (m_on_disconnect) m_on_disconnect(cid);
}

} // namespace inferno
