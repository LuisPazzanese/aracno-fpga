#pragma once
#include <stdint.h>
#include "hal/udp.h"

namespace aracno { namespace net {

// Enlace de gestos Pi → DE0 (S13). Datagramas de 12 B, little-endian:
//   AJG1 (Pi → DE0, porta 5600): "AJG1" seq:u32 gesto:u8 conf:u8 flags:u8 reservado:u8   (flags bit0 = pessoa vista)
//   AJS1 (DE0 → Pi, porta 5601): "AJS1" seq:u32 (eco do último AJG1) pose:u8 motion:u8 linked:u8 0
enum Gesture { G_NEUTRO = 0, G_BRACO_ESQ, G_BRACO_DIR, G_OI, G_OI_ESQ, G_DANCA };   // ESQ/DIR = lado da PESSOA; G_OI = mão DIREITA acenando, G_OI_ESQ = mão ESQUERDA; G_DANCA = dança

struct GesturePacket {
    uint32_t seq;
    uint8_t gesture;   // Gesture (valor > 5 vira G_NEUTRO)
    uint8_t conf;
    uint8_t flags;     // bit0 = pessoa vista
};

class GestureLink {
public:
    static const uint32_t LINK_TIMEOUT_MS = 1000;   // sem pacote válido por este tempo → link perdido
    static const int MAX_RECV_PER_POLL = 16;        // limite por ciclo do laço de controle
    static const int PACKET_SIZE = 12;
    static const uint16_t STATUS_PORT = 5601;

    GestureLink();
    bool open(uint16_t port = 5600);
    // Drena até 16 datagramas (não bloqueante). now_ms = relógio do laço.
    void poll(uint32_t now_ms);
    // Último pacote válido há menos de LINK_TIMEOUT_MS.
    bool linked(uint32_t now_ms) const { return have_ && static_cast<uint32_t>(now_ms - last_rx_ms_) < LINK_TIMEOUT_MS; }
    const GesturePacket& last() const { return last_; }
    uint32_t rx() const { return rx_; }        // pacotes aceitos
    uint32_t drops() const { return drops_; }  // malformados ou fora de ordem
    bool have_peer() const { return have_; }
    // Responde ao emissor do último pacote válido; sem peer não envia.
    void send_status(uint8_t pose, uint8_t motion, uint8_t linked);
    // Só para testes de loopback: porta de destino do status (padrão 5601).
    void set_status_port(uint16_t p) { status_port_ = p; }

private:
    hal::UdpSocket sock_;
    GesturePacket last_;
    uint32_t last_seq_;
    uint32_t last_rx_ms_;
    uint32_t rx_, drops_;
    uint32_t peer_ip_be_;
    uint16_t status_port_;
    bool have_;
};

}}  // namespace aracno::net
