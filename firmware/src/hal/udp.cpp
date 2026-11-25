#include "hal/udp.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#include <cerrno>
#include <cstring>

namespace aracno { namespace hal {

UdpSocket::UdpSocket() : fd_(-1) {}
UdpSocket::~UdpSocket() { close(); }

bool UdpSocket::open(uint16_t bind_port) {
    close();
    int fd = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return false;
    int one = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    int fl = ::fcntl(fd, F_GETFL, 0);
    if (fl < 0 || ::fcntl(fd, F_SETFL, fl | O_NONBLOCK) < 0) { ::close(fd); return false; }
    if (bind_port) {
        sockaddr_in a;
        std::memset(&a, 0, sizeof a);
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_ANY);
        a.sin_port = htons(bind_port);
        if (::bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof a) < 0) { ::close(fd); return false; }
    }
    fd_ = fd;
    return true;
}

int UdpSocket::recv(void* buf, int cap, uint32_t* src_ip_be, uint16_t* src_port) {
    if (fd_ < 0) return -1;
    sockaddr_in from;
    socklen_t fl = sizeof from;
    ssize_t n = ::recvfrom(fd_, buf, static_cast<size_t>(cap), MSG_DONTWAIT, reinterpret_cast<sockaddr*>(&from), &fl);
    if (n < 0) return -1;
    if (src_ip_be) *src_ip_be = from.sin_addr.s_addr;
    if (src_port) *src_port = ntohs(from.sin_port);
    return static_cast<int>(n);
}

bool UdpSocket::send_to(uint32_t ip_be, uint16_t port, const void* buf, int n) {
    if (fd_ < 0 || ip_be == 0 || port == 0) return false;
    sockaddr_in a;
    std::memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = ip_be;
    a.sin_port = htons(port);
    ssize_t r = ::sendto(fd_, buf, static_cast<size_t>(n), MSG_DONTWAIT, reinterpret_cast<sockaddr*>(&a), sizeof a);
    return r == n;
}

void UdpSocket::close() {
    if (fd_ >= 0) { ::close(fd_); fd_ = -1; }
}

uint32_t ipv4_from_text(const char* s) {
    in_addr a;
    if (!s || ::inet_pton(AF_INET, s, &a) != 1) return 0;
    return a.s_addr;
}

}}  // namespace aracno::hal
