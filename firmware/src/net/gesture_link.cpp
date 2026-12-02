#include "net/gesture_link.h"

#include <cstring>

namespace aracno { namespace net {

GestureLink::GestureLink()
    : last_seq_(0), last_rx_ms_(0), rx_(0), drops_(0), peer_ip_be_(0), status_port_(STATUS_PORT), have_(false) {
    last_.seq = 0; last_.gesture = G_NEUTRO; last_.conf = 0; last_.flags = 0;
}

bool GestureLink::open(uint16_t port) { return sock_.open(port); }

static uint32_t rd32le(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

void GestureLink::poll(uint32_t now_ms) {
    for (int i = 0; i < MAX_RECV_PER_POLL; ++i) {
        uint8_t buf[32];   // maior que o pacote: datagrama longo não vira um pacote de 12 B truncado
        uint32_t ip = 0;
        int n = sock_.recv(buf, sizeof buf, &ip, 0);
        if (n < 0) break;
        if (n != PACKET_SIZE || std::memcmp(buf, "AJG1", 4) != 0) { ++drops_; continue; }
        uint32_t seq = rd32le(buf + 4);
        // Repetido/atrasado (até 99 para trás) é descartado; salto grande para trás (reinício do emissor) e volta do u32
        // são aceitos. Com o link já perdido (≥ LINK_TIMEOUT_MS sem pacote) qualquer seq é aceito: reinício curto do emissor.
        int32_t d = static_cast<int32_t>(seq - last_seq_);
        if (have_ && linked(now_ms) && d <= 0 && d > -100) { ++drops_; continue; }
        last_seq_ = seq;
        last_.seq = seq;
        last_.gesture = buf[8] > G_OI_ESQ ? static_cast<uint8_t>(G_NEUTRO) : buf[8];
        last_.conf = buf[9];
        last_.flags = buf[10];
        last_rx_ms_ = now_ms;
        peer_ip_be_ = ip;
        have_ = true;
        ++rx_;
    }
}

void GestureLink::send_status(uint8_t pose, uint8_t motion, uint8_t linked) {
    if (!have_) return;
    uint8_t b[PACKET_SIZE];
    std::memcpy(b, "AJS1", 4);
    b[4] = static_cast<uint8_t>(last_.seq);
    b[5] = static_cast<uint8_t>(last_.seq >> 8);
    b[6] = static_cast<uint8_t>(last_.seq >> 16);
    b[7] = static_cast<uint8_t>(last_.seq >> 24);
    b[8] = pose; b[9] = motion; b[10] = linked; b[11] = 0;
    sock_.send_to(peer_ip_be_, status_port_, b, PACKET_SIZE);
}

}}  // namespace aracno::net
