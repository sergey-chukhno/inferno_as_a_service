#ifndef INFERNO_HTTP2_SERVER_HPP
#define INFERNO_HTTP2_SERVER_HPP

#include <cstdint>
#include <string>
#include <vector>
#include <functional>
#include <memory>

#include <nghttp2/nghttp2.h>

#include "../../../common/include/Transport.hpp"

struct ssl_ctx_st;
struct ssl_st;

namespace inferno {

struct HttpClient {
    int                      id;
    struct ssl_st*           ssl;
    struct nghttp2_session*  session;
    struct nghttp2_session_callbacks* callbacks;
    int                      fd;
    bool                     handshake_done;
    bool                     greeting_sent;
    bool                     greeting_generated;
    uint8_t                  greeting[64];
    std::vector<uint8_t>     recv_buf;
    std::vector<uint8_t>     send_buf;
};

class Http2Server {
public:
    using DataCallback = std::function<void(int client_id, const uint8_t*, size_t)>;

    Http2Server();
    ~Http2Server();

    Http2Server(const Http2Server&) = delete;
    Http2Server& operator=(const Http2Server&) = delete;

    bool start(uint16_t port, DataCallback on_data);
    void stop();
    bool isRunning() const;

    void poll();
    int sendResponse(int client_id, const uint8_t* data, size_t len);
    int listenFd() const { return m_listen_fd; }

private:
    int                      m_listen_fd;
    bool                     m_running;
    DataCallback             m_on_data;
    struct ssl_ctx_st*       m_ctx;
    std::vector<HttpClient>  m_clients;
    int                      m_next_client_id;

    bool setupTls();
    bool setNonBlocking(int fd);
    void acceptNewClient();
    void pollClient(HttpClient& client);
    bool trySslAccept(HttpClient& client);
    bool trySslRead(HttpClient& client);
    bool trySslWrite(HttpClient& client);
    void handleGreeting(HttpClient& client, const uint8_t* data, size_t len);
    void closeClient(int idx);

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
};

} // namespace inferno

#endif
