#pragma once
#include <stdint.h>

namespace aracno { namespace hal {

// Socket UDP IPv4 não bloqueante (S13: gestos do Pi). Sem alocação; só syscalls.
// Endereços e portas em ordem do host, exceto `ip_be` (ordem de rede, como in_addr.s_addr).
class UdpSocket {
public:
    UdpSocket();
    ~UdpSocket();
    // bind_port 0 = sem bind (só envia). SO_REUSEADDR + O_NONBLOCK. false se socket/bind falhar.
    bool open(uint16_t bind_port);
    bool is_open() const { return fd_ >= 0; }
    // Recebe um datagrama sem bloquear (MSG_DONTWAIT). Devolve o tamanho recebido (truncado a `cap`) ou -1 se nada.
    // src_ip_be / src_port (opcionais) recebem a origem.
    int recv(void* buf, int cap, uint32_t* src_ip_be = 0, uint16_t* src_port = 0);
    bool send_to(uint32_t ip_be, uint16_t port, const void* buf, int n);
    void close();
private:
    int fd_;
    UdpSocket(const UdpSocket&);
    UdpSocket& operator=(const UdpSocket&);
};

// "10.0.0.2" → endereço em ordem de rede; 0 se inválido.
uint32_t ipv4_from_text(const char* s);

}}  // namespace aracno::hal
