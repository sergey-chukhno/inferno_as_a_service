#ifndef INFERNO_C2_TRANSPORT_HPP
#define INFERNO_C2_TRANSPORT_HPP

#include <cstdint>
#include <string>
#include <vector>
#include <memory>
#include <optional>

#include "Transport.hpp"
#include "Packet.hpp"

namespace inferno {

class C2Transport {
public:
    explicit C2Transport(std::unique_ptr<ITransport> transport);
    ~C2Transport();

    C2Transport(const C2Transport&) = delete;
    C2Transport& operator=(const C2Transport&) = delete;
    C2Transport(C2Transport&&) noexcept;
    C2Transport& operator=(C2Transport&&) noexcept;

    bool connect(const std::string& host, uint16_t port);
    void disconnect();
    bool isConnected() const;

    // Malleable C2 packet I/O
    ssize_t sendPacket(uint16_t opcode, const std::string& payload);
    std::optional<Packet> receivePacket(std::vector<uint8_t>& buffer);

    // Raw I/O for greeting exchange
    bool sendRaw(const uint8_t* data, size_t len);
    int recvRaw(uint8_t* buf, size_t max_len);

    // Greeting exchange (platform-agnostic)
    bool performGreetingExchange();

    // Session key management
    void setSessionKey(const uint8_t* key, size_t len);
    bool hasSessionKey() const;

    // Accessors
    ITransport& transport() { return *m_transport; }
    const std::string& getIp() const { return m_ip; }

private:
    std::unique_ptr<ITransport> m_transport;
    std::string                 m_ip;
    uint8_t                     m_session_key[Packet::SESSION_KEY_SIZE]{};
    uint64_t                    m_send_counter = 0;
    uint64_t                    m_recv_counter = 0;
    bool                        m_malleable = false;
};

} // namespace inferno

#endif
