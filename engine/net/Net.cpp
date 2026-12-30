#include "net/Net.h"

#if defined(_WIN32)
  #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
  #endif
  #include <winsock2.h>
  #include <ws2tcpip.h>
  #pragma comment(lib, "ws2_32.lib")
  using socklen_t = int;
  using ssize_t = int;
  static bool wsaInit() {
      static bool done = false;
      if (!done) { WSADATA d; WSAStartup(MAKEWORD(2, 2), &d); done = true; }
      return true;
  }
#else
  #include <sys/socket.h>
  #include <sys/types.h>
  #include <netinet/in.h>
  #include <arpa/inet.h>
  #include <netdb.h>
  #include <unistd.h>
  #include <fcntl.h>
  #include <cerrno>
#endif

namespace xem::net {

UdpSocket::~UdpSocket() { close(); }

int UdpSocket::bind(int port) {
#if defined(_WIN32)
    wsaInit();
#endif
    sock = (int)::socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) return -1;

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((u16)port);
    if (::bind(sock, (sockaddr*)&addr, sizeof(addr)) != 0) { close(); return -1; }

    socklen_t len = sizeof(addr);
    if (::getsockname(sock, (sockaddr*)&addr, &len) != 0) return port;
    return ntohs(addr.sin_port);
}

bool UdpSocket::sendTo(const std::string& host, int port, const std::vector<u8>& data) {
    if (sock < 0) return false;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons((u16)port);
    if (::inet_pton(AF_INET, host.c_str(), &addr.sin_addr) != 1) {
        // Hostname fallback via getaddrinfo.
        addrinfo hints{};
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_DGRAM;
        addrinfo* res = nullptr;
        if (::getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &res) != 0 || !res)
            return false;
        std::memcpy(&addr, res->ai_addr, sizeof(sockaddr_in));
        ::freeaddrinfo(res);
    }
    ssize_t n = ::sendto(sock, (const char*)data.data(), (int)data.size(), 0,
                         (sockaddr*)&addr, sizeof(addr));
    return n == (ssize_t)data.size();
}

bool UdpSocket::receive(std::vector<u8>& data, int timeoutMs,
                        std::string* fromHost, int* fromPort) {
    if (sock < 0) return false;

#if defined(_WIN32)
    DWORD tv = timeoutMs;
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tv, sizeof(tv));
#else
    timeval tv{};
    tv.tv_sec = timeoutMs / 1000;
    tv.tv_usec = (timeoutMs % 1000) * 1000;
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
#endif

    u8 buf[65536];
    sockaddr_in from{};
    socklen_t fromLen = sizeof(from);
    ssize_t n = ::recvfrom(sock, (char*)buf, sizeof(buf), 0, (sockaddr*)&from, &fromLen);
    if (n <= 0) return false;
    data.assign(buf, buf + n);
    if (fromHost) {
        char ip[INET_ADDRSTRLEN] = {0};
        ::inet_ntop(AF_INET, &from.sin_addr, ip, sizeof(ip));
        *fromHost = ip;
    }
    if (fromPort) *fromPort = ntohs(from.sin_port);
    return true;
}

void UdpSocket::close() {
    if (sock >= 0) {
#if defined(_WIN32)
        ::closesocket(sock);
#else
        ::close(sock);
#endif
        sock = -1;
    }
}

} // namespace xem::net
