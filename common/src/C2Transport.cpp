#include "C2Transport.hpp"
#include "CryptoContext.hpp"

#include <cstdio>
#include <cstring>
#include <iostream>

namespace inferno {

C2Transport::C2Transport(std::unique_ptr<ITransport> transport)
    : m_transport(std::move(transport)) {}

C2Transport::~C2Transport() { disconnect(); }

C2Transport::C2Transport(C2Transport&&) noexcept = default;
C2Transport& C2Transport::operator=(C2Transport&&) noexcept = default;

bool C2Transport::connect(const std::string& host, uint16_t port) {
    if (!m_transport) return false;
    if (m_transport->isConnected()) disconnect();

    if (!m_transport->connect(host, port)) return false;
    m_ip = host;

    if (!performGreetingExchange()) {
        std::cerr << "[C2Transport] Greeting exchange failed" << std::endl;
        m_transport->disconnect();
        return false;
    }
    return true;
}

void C2Transport::disconnect() {
    if (m_transport) m_transport->disconnect();
    std::memset(m_session_key, 0, sizeof(m_session_key));
    m_send_counter = 0;
    m_recv_counter = 0;
    m_malleable = false;
    m_ip.clear();
}

bool C2Transport::isConnected() const {
    return m_transport && m_transport->isConnected();
}

bool C2Transport::performGreetingExchange() {
    std::cerr << "[C2Transport] performGreetingExchange called, transport type="
              << static_cast<int>(m_transport ? m_transport->type() : TransportType::TCP)
              << " connected=" << (m_transport ? m_transport->isConnected() : false) << std::endl;
    if (!m_transport || !m_transport->isConnected()) return false;

    if (m_transport->type() == TransportType::HTTP2) {
        uint8_t magic = 0x00;
        if (m_transport->send(&magic, 1) != 1) return false;

        uint8_t greeting[CryptoContext::GREETING_SIZE];
        int n = m_transport->recv(greeting, sizeof(greeting));
        if (n != static_cast<int>(sizeof(greeting))) return false;

        auto key = CryptoContext::deriveSessionKey(greeting);
        std::cerr << "[C2Transport] HTTP/2 greeting received, key[0]=0x" << std::hex
                  << (key.size() > 0 ? static_cast<int>(key[0]) : 0)
                  << " size=" << std::dec << key.size()
                  << " m_session_key_size=" << sizeof(m_session_key) << std::endl;
        if (key.size() != sizeof(m_session_key)) {
            std::cerr << "[C2Transport] KEY SIZE MISMATCH! got=" << key.size()
                      << " expected=" << sizeof(m_session_key) << std::endl;
            return false;
        }
        setSessionKey(key.data(), key.size());
        return true;
    }

    // TCP: server sends greeting first (after TCP connect)
    uint8_t greeting[CryptoContext::GREETING_SIZE];
    int n = m_transport->recv(greeting, sizeof(greeting));
    if (n != static_cast<int>(sizeof(greeting))) return false;

    auto key = CryptoContext::deriveSessionKey(greeting);
    std::cerr << "[C2Transport] TCP greeting received, key[0]=0x" << std::hex
              << (key.size() > 0 ? static_cast<int>(key[0]) : 0)
              << " size=" << std::dec << key.size() << std::endl;
    if (key.size() != sizeof(m_session_key)) return false;
    setSessionKey(key.data(), key.size());
    return true;
}

ssize_t C2Transport::sendPacket(uint16_t opcode, const std::string& payload) {
    if (!m_transport || !m_transport->isConnected()) return -1;

    std::vector<uint8_t> data;
    if (m_malleable) {
        Packet p(opcode, payload, m_session_key, m_send_counter);
        data = p.serialize();
        ++m_send_counter;
    } else {
        Packet p(opcode, payload);
        data = p.serialize();
    }
    if (data.empty()) return -1;

    int sent = m_transport->send(data.data(), data.size());
    if (sent < 0) return -1;
    return static_cast<ssize_t>(sent);
}

std::optional<Packet> C2Transport::receivePacket(std::vector<uint8_t>& buffer) {
    if (!m_transport || !m_transport->isConnected()) return std::nullopt;

    if (m_malleable) {
        auto result = Packet::deserialize(buffer, m_session_key, m_recv_counter);
        if (result.has_value()) ++m_recv_counter;
        return result;
    }
    return Packet::deserialize(buffer, nullptr, 0);
}

bool C2Transport::sendRaw(const uint8_t* data, size_t len) {
    if (!m_transport || !m_transport->isConnected()) return false;
    return m_transport->send(data, len) == static_cast<int>(len);
}

int C2Transport::recvRaw(uint8_t* buf, size_t max_len) {
    if (!m_transport || !m_transport->isConnected()) return -1;
    return m_transport->recv(buf, max_len);
}

void C2Transport::setSessionKey(const uint8_t* key, size_t len) {
    if (key == nullptr || len != sizeof(m_session_key)) {
        std::memset(m_session_key, 0, sizeof(m_session_key));
        m_send_counter = 0;
        m_recv_counter = 0;
        m_malleable = false;
        return;
    }
    std::memcpy(m_session_key, key, sizeof(m_session_key));
    m_send_counter = 0;
    m_recv_counter = 0;
    m_malleable = true;
}

bool C2Transport::hasSessionKey() const {
    return m_malleable;
}

} // namespace inferno
