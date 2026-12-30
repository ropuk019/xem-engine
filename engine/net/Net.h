#pragma once
#include "core/Common.h"

namespace xem::net {

// Minimal real UDP socket wrapper (POSIX + Winsock-compatible surface).
// Used for the engine's networking module and loopback tests.
class UdpSocket {
public:
    UdpSocket() = default;
    ~UdpSocket();
    UdpSocket(const UdpSocket&) = delete;
    UdpSocket& operator=(const UdpSocket&) = delete;

    // Binds to a local port (0 = ephemeral). Returns actual port or -1.
    int bind(int port);
    bool sendTo(const std::string& host, int port, const std::vector<u8>& data);
    // Receives one datagram. Returns false on timeout/error; fromHost/fromPort
    // are filled when provided.
    bool receive(std::vector<u8>& data, int timeoutMs = 0,
                 std::string* fromHost = nullptr, int* fromPort = nullptr);
    void close();
    int handle() const { return sock; }

private:
    int sock = -1;
};

} // namespace xem::net
