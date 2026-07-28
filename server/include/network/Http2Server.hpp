#ifndef INFERNO_HTTP2_SERVER_HPP
#define INFERNO_HTTP2_SERVER_HPP

#include <cstdint>
#include <string>
#include <vector>
#include <list>
#include <functional>
#include <memory>

#ifdef INFERNO_HAVE_NGHTTP2
#include <nghttp2/nghttp2.h>
#endif

#include "../../../common/include/Transport.hpp"

struct ssl_ctx_st;
struct ssl_st;

namespace inferno {

struct HttpClient {
    int                      id;
    struct ssl_st*           ssl;
#ifdef INFERNO_HAVE_NGHTTP2
    struct nghttp2_session*  session;
    struct nghttp2_session_callbacks* callbacks;
#else
    void*                    session;
    void*                    callbacks;
#endif
    int                      fd;
    bool                     handshake_done;
    int32_t                  last_stream_id;
    std::vector<uint8_t>     recv_buf;
    std::vector<uint8_t>     send_buf;
    std::vector<uint8_t>     pending_response;
};

class Http2Server {
public:
    using DataCallback = std::function<void(int client_id, const uint8_t*, size_t)>;
    using DisconnectCallback = std::function<void(int client_id)>;

    Http2Server();
    ~Http2Server();

    Http2Server(const Http2Server&) = delete;
    Http2Server& operator=(const Http2Server&) = delete;

    bool start(uint16_t port, DataCallback on_data, DisconnectCallback on_disconnect = nullptr);
    void stop();
    bool isRunning() const;

    void poll();
    int sendResponse(int client_id, const uint8_t* data, size_t len);
    int listenFd() const { return m_listen_fd; }

private:
    int                      m_listen_fd;
    bool                     m_running;
    DataCallback             m_on_data;
    DisconnectCallback       m_on_disconnect;
    struct ssl_ctx_st*       m_ctx;
    std::list<HttpClient>    m_clients;
    int                      m_next_client_id;

    bool setupTls();
    bool setNonBlocking(int fd);
    void acceptNewClient();
    void pollClient(HttpClient& client);
    bool trySslAccept(HttpClient& client);
    bool trySslRead(HttpClient& client);
    bool trySslWrite(HttpClient& client);
    void closeClient(std::list<HttpClient>::iterator it);
    std::list<HttpClient>::iterator findClientIt(HttpClient& client);

#ifdef INFERNO_HAVE_NGHTTP2
    static int onFrameRecv(nghttp2_session* session,
                            const nghttp2_frame* frame,
                            void* user_data);
    static int onDataChunkRecv(nghttp2_session* session,
                                uint8_t flags, int32_t stream_id,
                                const uint8_t* data, size_t len,
                                void* user_data);
    static ssize_t onSendCallback(nghttp2_session* session,
                                   const uint8_t* data, size_t len,
                                   int flags, void* user_data);
    static int onBeginHeaders(nghttp2_session* session,
                              const nghttp2_frame* frame,
                              void* user_data);
#endif
};

} // namespace inferno

#endif
