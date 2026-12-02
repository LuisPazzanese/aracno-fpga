// S13: enlace de gestos (GestureLink, socket UDP real em loopback) e cérebro Mimica contra o Spider com FakeRegs,
// num harness que emula o despacho do main (códigos especiais → start só com o stepper ocioso; STOP → stop_after_cycle).
#include <cstdio>
#include <cstring>
#include "hal/lwbridge.h"
#include "hal/udp.h"
#include "motor/pwm.h"
#include "motor/spider.h"
#include "net/gesture_link.h"
#include "app/mimica.h"
#include "fake_regs.h"

using namespace aracno;
using namespace aracno::motor;
using aracno::app::Mimica;
using aracno::net::GesturePacket;

static int fails = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FALHA linha %d: %s\n", __LINE__, msg); ++fails; } } while (0)

// ---------------------------------------------------------------------------------------------------------------
// (a) GestureLink

static void make_pkt(uint8_t* b, const char* magic, uint32_t seq, uint8_t gesture, uint8_t conf, uint8_t flags) {
    std::memcpy(b, magic, 4);
    b[4] = static_cast<uint8_t>(seq); b[5] = static_cast<uint8_t>(seq >> 8);
    b[6] = static_cast<uint8_t>(seq >> 16); b[7] = static_cast<uint8_t>(seq >> 24);
    b[8] = gesture; b[9] = conf; b[10] = flags; b[11] = 0;
}

static void link_tests() {
    static const uint16_t PORT = 56000, PEER_PORT = 56001, PORT2 = 56002;
    uint32_t lo = hal::ipv4_from_text("127.0.0.1");
    CHECK(lo != 0, "ipv4_from_text 127.0.0.1");
    CHECK(hal::ipv4_from_text("10.0.0.2") != 0 && hal::ipv4_from_text("lixo") == 0 && hal::ipv4_from_text("300.1.1.1") == 0, "ipv4_from_text inválido → 0");

    net::GestureLink link;
    link.set_status_port(PEER_PORT);
    CHECK(link.open(PORT), "link abre 56000");
    hal::UdpSocket peer;
    CHECK(peer.open(PEER_PORT), "peer abre 56001");

    uint8_t b[12];
    CHECK(!link.have_peer() && !link.linked(0) && link.rx() == 0, "estado inicial");

    // pacote válido
    make_pkt(b, "AJG1", 5, net::G_BRACO_DIR, 80, 1);
    CHECK(peer.send_to(lo, PORT, b, 12), "envia seq 5");
    link.poll(100);
    CHECK(link.rx() == 1 && link.last().seq == 5 && link.last().gesture == net::G_BRACO_DIR && link.last().conf == 80 && link.last().flags == 1,
          "pacote válido → last()");
    CHECK(link.have_peer() && link.linked(100), "peer e linked após pacote");

    // magic errado e 11 B → ignorados, contam em drops
    make_pkt(b, "AJX1", 6, 1, 80, 1);
    peer.send_to(lo, PORT, b, 12);
    make_pkt(b, "AJG1", 6, 1, 80, 1);
    peer.send_to(lo, PORT, b, 11);
    uint8_t big[13]; make_pkt(big, "AJG1", 6, 1, 80, 1); big[12] = 0;
    peer.send_to(lo, PORT, big, 13);
    link.poll(110);
    CHECK(link.rx() == 1 && link.drops() == 3 && link.last().seq == 5, "magic errado, 11 B e 13 B ignorados e contados");

    // gesto fora de 0..3 vira neutro
    make_pkt(b, "AJG1", 6, 9, 80, 1);
    peer.send_to(lo, PORT, b, 12);
    link.poll(120);
    CHECK(link.last().seq == 6 && link.last().gesture == net::G_NEUTRO, "gesto > 3 vira G_NEUTRO");

    // seq 7 aceito; 6 (atrasado) e 7 (repetido) descartados
    uint32_t d0 = link.drops();
    make_pkt(b, "AJG1", 7, net::G_OI, 90, 1); peer.send_to(lo, PORT, b, 12);
    link.poll(140);
    CHECK(link.last().seq == 7 && link.last().gesture == net::G_OI, "seq 7 aceito");
    make_pkt(b, "AJG1", 6, net::G_BRACO_ESQ, 90, 1); peer.send_to(lo, PORT, b, 12);
    make_pkt(b, "AJG1", 7, net::G_BRACO_ESQ, 90, 1); peer.send_to(lo, PORT, b, 12);
    link.poll(150);
    CHECK(link.last().seq == 7 && link.last().gesture == net::G_OI && link.drops() == d0 + 2, "seq 6 e 7 repetidos descartados");

    // reinício curto do emissor (seq 1 logo após 7, link ainda ativo): descartado como atrasado (d = -6)
    make_pkt(b, "AJG1", 1, net::G_BRACO_ESQ, 90, 1); peer.send_to(lo, PORT, b, 12);
    link.poll(160);
    CHECK(link.last().seq == 7, "seq 1 com link ativo e d > -100 é descartado");
    // ... mas com o link perdido (>= 1000 ms sem pacote válido) qualquer seq é aceito: reinício do emissor
    CHECK(!link.linked(1140) && link.linked(1139), "linked vira falso 1000 ms após o último pacote válido (t=140)");
    peer.send_to(lo, PORT, b, 12);
    link.poll(1300);
    CHECK(link.last().seq == 1 && link.last().gesture == net::G_BRACO_ESQ && link.linked(1300), "seq 1 aceito após link perdido (reinício)");

    // salto grande para trás com o link ativo (reinício do emissor após > 100 pacotes) e volta do u32
    make_pkt(b, "AJG1", 5000, 1, 90, 1); peer.send_to(lo, PORT, b, 12); link.poll(1320);
    CHECK(link.last().seq == 5000, "seq 5000 aceito");
    make_pkt(b, "AJG1", 1, 2, 90, 1); peer.send_to(lo, PORT, b, 12); link.poll(1340);
    CHECK(link.last().seq == 1, "seq 1 após 5000 (d = -4999) aceito: reinício");
    make_pkt(b, "AJG1", 0xFFFFFFF0u, 2, 90, 1); peer.send_to(lo, PORT, b, 12); link.poll(1360);
    make_pkt(b, "AJG1", 5, 2, 90, 1); peer.send_to(lo, PORT, b, 12); link.poll(1380);
    CHECK(link.last().seq == 5, "volta do u32 (0xFFFFFFF0 → 5) aceita");

    // 40 datagramas enfileirados → poll consome no máximo 16 por chamada
    for (uint32_t i = 0; i < 40; ++i) { make_pkt(b, "AJG1", 20000 + i, 1, 90, 1); peer.send_to(lo, PORT, b, 12); }
    uint32_t r0 = link.rx();
    link.poll(2000);
    CHECK(link.rx() == r0 + 16 && link.last().seq == 20015, "1º poll consome 16");
    link.poll(2020);
    CHECK(link.rx() == r0 + 32 && link.last().seq == 20031, "2º poll consome mais 16");
    link.poll(2040);
    CHECK(link.rx() == r0 + 40 && link.last().seq == 20039, "3º poll consome os 8 restantes");
    link.poll(2060);
    CHECK(link.rx() == r0 + 40, "4º poll não acha nada (não bloqueia)");

    // linked() com tempo simulado: último pacote válido em t=2040
    CHECK(link.linked(2040 + 999) && !link.linked(2040 + 1000), "linked: < 1000 ms");

    // status: sem peer não envia; com peer entrega AJS1 com o seq ecoado
    {
        net::GestureLink nopeer;
        nopeer.set_status_port(PEER_PORT);
        CHECK(nopeer.open(PORT2), "link sem peer abre 56002");
        nopeer.send_status(1, 2, 1);
        uint8_t rb[32];
        CHECK(peer.recv(rb, sizeof rb) < 0, "sem peer não envia status");
    }
    link.send_status(2, M_WAVE, 1);
    uint8_t rb[32];
    int n = peer.recv(rb, sizeof rb);
    CHECK(n == 12, "status de 12 B");
    if (n == 12) {
        CHECK(std::memcmp(rb, "AJS1", 4) == 0, "status magic AJS1");
        uint32_t echo = rb[4] | (rb[5] << 8) | (rb[6] << 16) | (static_cast<uint32_t>(rb[7]) << 24);
        CHECK(echo == 20039, "seq ecoado = último AJG1");
        CHECK(rb[8] == 2 && rb[9] == M_WAVE && rb[10] == 1 && rb[11] == 0, "pose, motion, linked, 0");
    }
    CHECK(peer.recv(rb, sizeof rb) < 0, "um status por chamada");
}

// ---------------------------------------------------------------------------------------------------------------
// (b) Mimica + Spider + FakeRegs

struct Rig {
    FakeRegs regs;
    PwmBank pwm;
    Spider sp;
    Mimica m;
    GesturePacket g;
    bool linked;
    uint32_t t;
    int starts[N_MOTIONS];
    Motion order[64];   // movimentos disparados, em ordem
    int norder;
    int wave_busy_cycles;
    bool costas;   // o main escolhe M_WAVE_LF no lugar de M_WAVE quando --costas

    explicit Rig(bool costas_ = false) : m(30, costas_), linked(true), t(10000), norder(0), wave_busy_cycles(0), costas(costas_) {
        pwm.init(&regs);
        sp.attach(&pwm);
        g.seq = 0; g.gesture = net::G_NEUTRO; g.conf = 0; g.flags = 0;
        std::memset(starts, 0, sizeof starts);
    }

    void started(Motion mo, uint8_t reps) {
        if (sp.busy()) return;
        if (sp.start(mo, reps, t)) { ++starts[mo]; if (norder < 64) order[norder++] = mo; }
    }

    // Um ciclo do laço de 20 ms: cérebro → despacho do main → settle → tick. Devolve o código do cérebro.
    uint8_t cycle() {
        Cmd c = m.next(sp, g, linked);
        if (sp.aborted()) sp.wake();   // main: escalonado, uma perna por tick
        else switch (c.action) {
            case Mimica::STAND_REQUEST:  if (!sp.busy() && sp.current() != M_STAND) started(M_STAND, 1); break;
            case Mimica::RAISE_L_REQUEST: started(M_RAISE_LF, 1); break;
            case Mimica::RAISE_R_REQUEST: started(M_RAISE_RF, 1); break;
            case Mimica::WAVE_REQUEST:    started(costas ? M_WAVE_LF : M_WAVE, 1); break;
            case Mimica::LOWER_REQUEST:   started(M_LOWER_RF, 1); break;
            case Mimica::LOWER_L_REQUEST: started(M_LOWER_LF, 1); break;
            default:   // STOP (o main: motion_for(STOP) = M_NONE → stop_after_cycle se ocupado); nunca anda
                CHECK(c.action == STOP, "o cérebro só devolve STOP ou código especial");
                if (sp.busy()) sp.stop_after_cycle();
                break;
        }
        if (sp.busy() && (sp.current() == M_WAVE || sp.current() == M_WAVE_LF)) ++wave_busy_cycles;
        regs.settle(); t += 20; sp.tick(t);
        return c.action;
    }
    // Um pacote novo (seq novo) com o gesto dado e um ciclo do laço.
    uint8_t send(uint8_t gesture, uint8_t conf = 90, uint8_t flags = 1) {
        ++g.seq; g.gesture = gesture; g.conf = conf; g.flags = flags;
        return cycle();
    }
    void idle(int max = 600) { int k = 0; while ((sp.busy() || sp.aborted()) && k++ < max) cycle(); }
    void stand_up() {   // roda até levantar e ficar ocioso, com pacotes neutros
        int k = 0;
        while (!(m.stood() && !sp.busy()) && k++ < 2000) cycle();
        cycle();
    }
    // `n` pacotes iguais; devolve o código do último
    uint8_t send_n(uint8_t gesture, int n, uint8_t conf = 90, uint8_t flags = 1) {
        uint8_t c = 0;
        for (int i = 0; i < n; ++i) c = send(gesture, conf, flags);
        return c;
    }
    // roda até ocioso verificando que NUNCA devolve STOP com o stepper ocupado; devolve o 1º código do ciclo ocioso seguinte
    void run_busy_expect(uint8_t code, const char* msg) {
        int k = 0;
        while (sp.busy() && k++ < 600) {
            uint8_t c = cycle();
            if (c != code) { std::printf("FALHA linha %d: %s (código 0x%02x durante busy, esperado 0x%02x)\n", __LINE__, msg, c, code); ++fails; return; }
        }
    }
};

static void mimica_tests() {
    // --- levanta primeiro: STAND_REQUEST (0xFE) até o M_STAND terminar; gestos ignorados enquanto isso
    {
        Rig r;
        CHECK(r.cycle() == Mimica::STAND_REQUEST, "1º ciclo: STAND_REQUEST");
        CHECK(r.sp.busy() && r.sp.current() == M_STAND, "M_STAND disparado");
        for (int i = 0; i < 5 && r.sp.busy(); ++i) CHECK(r.send(net::G_BRACO_DIR) == Mimica::STAND_REQUEST, "levantando: ignora gestos");
        r.stand_up();
        CHECK(r.m.stood() && !r.sp.busy() && r.sp.last_completed() == M_STAND && r.m.pose() == Mimica::POSE_STAND, "em pé");
        CHECK(r.starts[M_STAND] == 1 && r.norder == 1, "só o M_STAND foi disparado");
    }

    // --- braço direito da pessoa → pata ESQUERDA (espelho); durante busy devolve 0xFB, nunca STOP; depois baixa com neutro
    {
        Rig r; r.stand_up();
        CHECK(r.send(net::G_BRACO_DIR) == STOP && r.send(net::G_BRACO_DIR) == STOP, "2 pacotes: ainda nada");
        CHECK(r.send(net::G_BRACO_DIR) == Mimica::RAISE_L_REQUEST, "3º pacote BRACO_DIR → RAISE_L_REQUEST");
        CHECK(r.sp.busy() && r.sp.current() == M_RAISE_LF, "M_RAISE_LF disparado");
        r.run_busy_expect(Mimica::RAISE_L_REQUEST, "RAISE_LF busy");
        CHECK(r.sp.last_completed() == M_RAISE_LF, "M_RAISE_LF completou");
        CHECK(r.cycle() == STOP && r.m.pose() == Mimica::POSE_RAISED_L, "pose L e nada mais a fazer");
        for (int i = 0; i < 50; ++i) r.cycle();
        CHECK(r.starts[M_RAISE_LF] == 1 && r.norder == 2, "um único RAISE_LF com o gesto mantido");
        // neutro ×3 (flags=0, conf=0) → LOWER
        CHECK(r.send(net::G_NEUTRO, 0, 0) == STOP && r.send(net::G_NEUTRO, 0, 0) == STOP, "2 neutros: ainda nada");
        CHECK(r.send(net::G_NEUTRO, 0, 0) == Mimica::LOWER_L_REQUEST, "3º neutro (sem conf, sem pessoa) com pose L → LOWER_L_REQUEST (0xF7)");
        CHECK(r.sp.busy() && r.sp.current() == M_LOWER_LF && r.starts[M_LOWER_RF] == 0, "pose L baixa com M_LOWER_LF, não com M_LOWER_RF");
        r.run_busy_expect(Mimica::LOWER_L_REQUEST, "LOWER_LF busy");
        CHECK(r.sp.last_completed() == M_LOWER_LF && r.cycle() == STOP && r.m.pose() == Mimica::POSE_STAND, "voltou à pose em pé");
    }

    // --- braço esquerdo → pata DIREITA
    {
        Rig r; r.stand_up();
        CHECK(r.send_n(net::G_BRACO_ESQ, 3) == Mimica::RAISE_R_REQUEST, "BRACO_ESQ ×3 → RAISE_R_REQUEST");
        r.run_busy_expect(Mimica::RAISE_R_REQUEST, "RAISE_RF busy");
        r.cycle();
        CHECK(r.m.pose() == Mimica::POSE_RAISED_R && r.starts[M_RAISE_RF] == 1, "pose R");
        // pose R + neutro → M_LOWER_RF (baixa RF primeiro) com 0xF8
        r.send(net::G_NEUTRO, 0, 0); r.send(net::G_NEUTRO, 0, 0);
        CHECK(r.send(net::G_NEUTRO, 0, 0) == Mimica::LOWER_REQUEST, "pose R + neutro → LOWER_REQUEST (0xF8)");
        CHECK(r.sp.current() == M_LOWER_RF && r.starts[M_LOWER_LF] == 0, "pose R baixa com M_LOWER_RF");
        r.run_busy_expect(Mimica::LOWER_REQUEST, "LOWER busy");
        r.cycle();
        CHECK(r.m.pose() == Mimica::POSE_STAND, "pose R voltou a STAND");
    }

    // --- pose L e alvo BRACO_ESQ → LOWER e, quando last_completed()==M_LOWER_RF, RAISE_R
    {
        Rig r; r.stand_up();
        r.send_n(net::G_BRACO_DIR, 3); r.idle(); r.cycle();
        CHECK(r.m.pose() == Mimica::POSE_RAISED_L, "pré: pose L");
        r.send(net::G_BRACO_ESQ); r.send(net::G_BRACO_ESQ);
        CHECK(r.send(net::G_BRACO_ESQ) == Mimica::LOWER_L_REQUEST, "BRACO_ESQ ×3 com pose L → LOWER_L_REQUEST");
        r.run_busy_expect(Mimica::LOWER_L_REQUEST, "LOWER_LF busy");
        CHECK(r.sp.last_completed() == M_LOWER_LF, "LOWER_LF completou");
        CHECK(r.cycle() == Mimica::RAISE_R_REQUEST, "só então RAISE_R_REQUEST");
        CHECK(r.order[r.norder - 2] == M_LOWER_LF && r.order[r.norder - 1] == M_RAISE_RF, "ordem: LOWER_LF, RAISE_RF");
        CHECK(r.starts[M_LOWER_RF] == 0, "L → R nunca usa M_LOWER_RF");
    }

    // --- oi ×3 → WAVE uma vez (1 start, 26 passos com os 3 balanços), 0xF9 durante todo o movimento, depois LOWER (M_LOWER_RF, nunca M_SLEEP_POSE); sem novo WAVE com o gesto mantido
    {
        Rig r; r.stand_up();
        CHECK(r.send(net::G_OI) == STOP && r.send(net::G_OI) == STOP, "2 oi: ainda nada");
        CHECK(r.send(net::G_OI) == Mimica::WAVE_REQUEST, "3º oi → WAVE_REQUEST");
        CHECK(r.sp.busy() && r.sp.current() == M_WAVE, "M_WAVE disparado");
        CHECK(r.sp.step_count() == 26, "um único start do M_WAVE já traz transferência de peso, aceno e 3 balanços (26 passos)");
        r.run_busy_expect(Mimica::WAVE_REQUEST, "WAVE busy (nunca STOP)");
        CHECK(r.sp.last_completed() == M_WAVE, "o WAVE completou (STOP não o cortou)");
        CHECK(r.wave_busy_cycles >= 26, "WAVE ocupou >= 26 ciclos do laço (26 passos num único start)");
        CHECK(r.m.pose() == Mimica::POSE_STAND, "pose() derivada ainda STAND com a RF no ar");
        CHECK(r.cycle() == Mimica::LOWER_REQUEST, "após o WAVE: LOWER_REQUEST (antes de qualquer outro pedido)");
        r.run_busy_expect(Mimica::LOWER_REQUEST, "LOWER busy");
        for (int i = 0; i < 200; ++i) r.cycle();
        CHECK(r.starts[M_WAVE] == 1 && r.starts[M_LOWER_RF] == 1 && r.starts[M_SLEEP_POSE] == 0, "um WAVE e um LOWER (M_LOWER_RF) enquanto o oi continua");
        // soltar o oi re-arma
        r.send_n(net::G_NEUTRO, 3, 0, 0);
        r.idle();
        CHECK(r.send_n(net::G_OI, 3) == Mimica::WAVE_REQUEST && r.starts[M_WAVE] == 2, "novo oi após neutro → 2º WAVE");
        r.idle();
    }

    // --- acena logo após braço levantado: LOWER e DEPOIS WAVE
    {
        Rig r; r.stand_up();
        r.send_n(net::G_BRACO_ESQ, 3); r.idle(); r.cycle();
        CHECK(r.m.pose() == Mimica::POSE_RAISED_R, "pré: pose R");
        r.send(net::G_OI); r.send(net::G_OI);
        CHECK(r.send(net::G_OI) == Mimica::LOWER_REQUEST, "oi com pose R → LOWER_REQUEST");
        r.run_busy_expect(Mimica::LOWER_REQUEST, "LOWER busy");
        CHECK(r.cycle() == Mimica::WAVE_REQUEST, "depois do LOWER → WAVE_REQUEST");
        CHECK(r.order[r.norder - 2] == M_LOWER_RF && r.order[r.norder - 1] == M_WAVE, "ordem: SLEEP_POSE, WAVE");
        r.idle();
    }

    // --- alvo muda para BRACO_DIR durante o WAVE: primeiro LOWER, só depois RAISE_L
    {
        Rig r; r.stand_up();
        r.send_n(net::G_OI, 3);
        CHECK(r.sp.current() == M_WAVE, "WAVE em curso");
        for (int i = 0; i < 8; ++i) r.cycle();   // meio do aceno
        CHECK(r.send_n(net::G_BRACO_DIR, 3) == Mimica::WAVE_REQUEST && r.sp.current() == M_WAVE, "durante o WAVE o código continua 0xF9");
        r.run_busy_expect(Mimica::WAVE_REQUEST, "WAVE busy");
        CHECK(r.sp.last_completed() == M_WAVE, "WAVE completou");
        CHECK(r.cycle() == Mimica::LOWER_REQUEST, "primeiro LOWER");
        r.run_busy_expect(Mimica::LOWER_REQUEST, "LOWER busy");
        CHECK(r.cycle() == Mimica::RAISE_L_REQUEST, "só depois RAISE_L");
        CHECK(r.order[r.norder - 3] == M_WAVE && r.order[r.norder - 2] == M_LOWER_RF && r.order[r.norder - 1] == M_RAISE_LF, "ordem: WAVE, SLEEP_POSE, RAISE_LF");
        r.idle();
    }

    // --- link perdido com a pose levantada → LOWER_REQUEST
    {
        Rig r; r.stand_up();
        r.send_n(net::G_BRACO_DIR, 3); r.idle(); r.cycle();
        CHECK(r.m.pose() == Mimica::POSE_RAISED_L, "pré: pose L");
        r.linked = false;
        CHECK(r.cycle() == Mimica::LOWER_L_REQUEST, "link perdido com pose L → LOWER_L_REQUEST");
        r.run_busy_expect(Mimica::LOWER_L_REQUEST, "LOWER_LF busy");
        CHECK(r.order[r.norder - 1] == M_LOWER_LF && r.starts[M_LOWER_RF] == 0, "link perdido com pose L baixa com M_LOWER_LF");
        CHECK(r.m.pose() == Mimica::POSE_STAND || r.cycle() == STOP, "no chão");
        // o pacote velho não vale quando o link volta: precisa de 3 pacotes novos
        r.linked = true;
        for (int i = 0; i < 10; ++i) CHECK(r.cycle() == STOP, "link volta com o pacote velho: nada");
        CHECK(r.send_n(net::G_BRACO_DIR, 3) == Mimica::RAISE_L_REQUEST, "3 pacotes novos levantam de novo");
        r.idle();
    }

    // --- 2 pacotes iguais + 1 diferente → nada muda; gesto fraco e sem pessoa não contam
    {
        Rig r; r.stand_up();
        int n0 = r.norder;
        CHECK(r.send(net::G_BRACO_DIR) == STOP && r.send(net::G_BRACO_DIR) == STOP && r.send(net::G_NEUTRO) == STOP, "2 iguais + 1 diferente: nada");
        CHECK(r.send(net::G_BRACO_DIR) == STOP && r.send(net::G_BRACO_DIR) == STOP && r.send(net::G_OI) == STOP, "idem com oi no fim");
        CHECK(r.send_n(net::G_BRACO_DIR, 6, 59) == STOP, "conf 59 (< 60) não conta");
        CHECK(r.send_n(net::G_BRACO_DIR, 6, 90, 0) == STOP, "sem pessoa (flags bit0 = 0) vira neutro");
        for (int i = 0; i < 20; ++i) CHECK(r.cycle() == STOP, "ciclos sem pacote novo: nada");
        CHECK(r.norder == n0, "nenhum movimento disparado");
    }

    // --- tombo: aborted() → STOP; depois do wake, levanta de novo
    {
        Rig r; r.stand_up();
        r.send_n(net::G_BRACO_DIR, 3); r.idle(); r.cycle();
        CHECK(r.starts[M_STAND] == 1, "pré: 1 M_STAND");
        r.sp.abort_now();
        Cmd c = r.m.next(r.sp, r.g, r.linked);
        CHECK(c.action == STOP, "aborted() → STOP");
        int k = 0;
        bool saw_stop = false;
        while (r.sp.aborted() && k++ < 200) { if (r.cycle() == STOP) saw_stop = true; }
        CHECK(saw_stop && !r.sp.aborted(), "religada (wake escalonado) com STOP durante o abort");
        CHECK(r.cycle() == Mimica::STAND_REQUEST, "depois do wake: STAND_REQUEST");
        r.idle();
        for (int i = 0; i < 30; ++i) CHECK(r.cycle() == STOP, "pacote velho do gesto não levanta a pata logo após o tombo");
        CHECK(r.starts[M_STAND] == 2 && r.m.stood() && r.m.pose() == Mimica::POSE_STAND, "levantou de novo (2º M_STAND) e a pose voltou a STAND");
        CHECK(r.send_n(net::G_BRACO_DIR, 3) == Mimica::RAISE_L_REQUEST, "3 pacotes novos levantam a pata de novo");
        r.idle();
    }

    // --- tombo com M_STAND como último movimento concluído: exige um 2º M_STAND (não vale o last_completed antigo)
    {
        Rig r; r.stand_up();
        CHECK(r.sp.last_completed() == M_STAND && r.starts[M_STAND] == 1, "pré: último concluído = M_STAND");
        r.sp.abort_now();
        int k = 0;
        while (r.sp.aborted() && k++ < 200) r.cycle();
        CHECK(!r.sp.aborted(), "religada");
        CHECK(r.cycle() == Mimica::STAND_REQUEST && r.sp.busy() && r.sp.current() == M_STAND, "pede e dispara um 2º M_STAND");
        CHECK(!r.m.stood(), "ainda não está em pé durante o 2º M_STAND");
        r.idle();
        r.cycle();
        CHECK(r.starts[M_STAND] == 2 && r.m.stood(), "2º M_STAND concluído");
    }

    // --- RAISE cortado pela segurança (stop_after_step): a pata pode estar no ar → baixa com o Reset do lado certo
    {
        Rig r; r.stand_up();
        r.send_n(net::G_BRACO_DIR, 3);
        CHECK(r.sp.busy(), "RAISE em curso");
        r.sp.stop_after_step();
        r.idle();
        CHECK(r.sp.last_completed() == M_STAND, "RAISE_LF cortado não conta como concluído");
        r.linked = false;   // alvo neutro; o pedido de baixar vem da pendência, antes de qualquer outro
        CHECK(r.cycle() == Mimica::LOWER_L_REQUEST, "RAISE_LF cortado → LOWER_L_REQUEST");
        r.idle();
        CHECK(r.order[r.norder - 1] == M_LOWER_LF, "baixou com M_LOWER_LF");
    }
    {
        Rig r; r.stand_up();
        r.send_n(net::G_BRACO_ESQ, 3);
        CHECK(r.sp.busy(), "RAISE em curso");
        r.sp.stop_after_step();
        r.idle();
        r.linked = false;
        CHECK(r.cycle() == Mimica::LOWER_REQUEST, "RAISE_RF cortado → LOWER_REQUEST");
        r.idle();
        CHECK(r.order[r.norder - 1] == M_LOWER_RF, "baixou com M_LOWER_RF");
    }
}

// --costas: espelho visto de trás (braço dir → pata dir, braço esq → pata esq, oi → M_WAVE_LF e LOWER_L depois).
static void costas_tests() {
    // --- braço direito → pata DIREITA (M_RAISE_RF); baixa com M_LOWER_RF
    {
        Rig r(true); r.stand_up();
        CHECK(r.send(net::G_BRACO_DIR) == STOP && r.send(net::G_BRACO_DIR) == STOP, "costas: 2 pacotes: ainda nada");
        CHECK(r.send(net::G_BRACO_DIR) == Mimica::RAISE_R_REQUEST, "costas: BRACO_DIR ×3 → RAISE_R_REQUEST");
        CHECK(r.sp.busy() && r.sp.current() == M_RAISE_RF && r.starts[M_RAISE_LF] == 0, "costas: BRACO_DIR dispara M_RAISE_RF");
        r.run_busy_expect(Mimica::RAISE_R_REQUEST, "costas: RAISE_RF busy");
        r.cycle();
        CHECK(r.m.pose() == Mimica::POSE_RAISED_R, "costas: pose R");
        r.send(net::G_NEUTRO, 0, 0); r.send(net::G_NEUTRO, 0, 0);
        CHECK(r.send(net::G_NEUTRO, 0, 0) == Mimica::LOWER_REQUEST, "costas: pose R + neutro → LOWER_REQUEST");
        CHECK(r.sp.current() == M_LOWER_RF && r.starts[M_LOWER_LF] == 0, "costas: pose R baixa com M_LOWER_RF");
        r.idle(); r.cycle();
        CHECK(r.m.pose() == Mimica::POSE_STAND, "costas: voltou a STAND");
    }
    // --- braço esquerdo → pata ESQUERDA (M_RAISE_LF); baixa com M_LOWER_LF
    {
        Rig r(true); r.stand_up();
        CHECK(r.send_n(net::G_BRACO_ESQ, 3) == Mimica::RAISE_L_REQUEST, "costas: BRACO_ESQ ×3 → RAISE_L_REQUEST");
        CHECK(r.sp.busy() && r.sp.current() == M_RAISE_LF && r.starts[M_RAISE_RF] == 0, "costas: BRACO_ESQ dispara M_RAISE_LF");
        r.run_busy_expect(Mimica::RAISE_L_REQUEST, "costas: RAISE_LF busy");
        r.cycle();
        CHECK(r.m.pose() == Mimica::POSE_RAISED_L, "costas: pose L");
        r.send(net::G_NEUTRO, 0, 0); r.send(net::G_NEUTRO, 0, 0);
        CHECK(r.send(net::G_NEUTRO, 0, 0) == Mimica::LOWER_L_REQUEST, "costas: pose L + neutro → LOWER_L_REQUEST");
        CHECK(r.sp.current() == M_LOWER_LF && r.starts[M_LOWER_RF] == 0, "costas: pose L baixa com M_LOWER_LF");
        r.idle();
    }
    // --- oi ×3 → M_WAVE_LF (não M_WAVE) com 0xF9 durante os 18 passos; depois LOWER_L_REQUEST (LF no ar), nunca LOWER_REQUEST
    {
        Rig r(true); r.stand_up();
        CHECK(r.send(net::G_OI) == STOP && r.send(net::G_OI) == STOP, "costas: 2 oi: ainda nada");
        CHECK(r.send(net::G_OI) == Mimica::WAVE_REQUEST, "costas: 3º oi → WAVE_REQUEST");
        CHECK(r.sp.busy() && r.sp.current() == M_WAVE_LF && r.starts[M_WAVE] == 0, "costas: oi dispara M_WAVE_LF, não M_WAVE");
        r.run_busy_expect(Mimica::WAVE_REQUEST, "costas: WAVE_LF busy (nunca STOP)");
        CHECK(r.sp.last_completed() == M_WAVE_LF, "costas: o WAVE_LF completou");
        CHECK(r.wave_busy_cycles >= 26, "costas: WAVE_LF ocupou >= 26 ciclos do laço (26 passos num único start)");
        CHECK(r.m.pose() == Mimica::POSE_STAND, "costas: pose() derivada ainda STAND com a LF no ar");
        CHECK(r.cycle() == Mimica::LOWER_L_REQUEST, "costas: após o WAVE_LF: LOWER_L_REQUEST");
        CHECK(r.sp.busy() && r.sp.current() == M_LOWER_LF, "costas: baixa com M_LOWER_LF");
        r.run_busy_expect(Mimica::LOWER_L_REQUEST, "costas: LOWER_LF busy");
        for (int i = 0; i < 200; ++i) r.cycle();
        CHECK(r.starts[M_WAVE_LF] == 1 && r.starts[M_LOWER_LF] == 1 && r.starts[M_LOWER_RF] == 0 && r.starts[M_WAVE] == 0,
              "costas: um WAVE_LF e um LOWER_LF enquanto o oi continua");
        r.send_n(net::G_NEUTRO, 3, 0, 0);
        r.idle();
        CHECK(r.send_n(net::G_OI, 3) == Mimica::WAVE_REQUEST && r.starts[M_WAVE_LF] == 2, "costas: novo oi após neutro → 2º WAVE_LF");
        r.idle();
    }
    // --- pose R e alvo BRACO_ESQ (pata esq): baixa RF primeiro (M_LOWER_RF) e só depois RAISE_L
    {
        Rig r(true); r.stand_up();
        r.send_n(net::G_BRACO_DIR, 3); r.idle(); r.cycle();
        CHECK(r.m.pose() == Mimica::POSE_RAISED_R, "costas: pré: pose R");
        r.send(net::G_BRACO_ESQ); r.send(net::G_BRACO_ESQ);
        CHECK(r.send(net::G_BRACO_ESQ) == Mimica::LOWER_REQUEST, "costas: BRACO_ESQ com pose R → LOWER_REQUEST primeiro");
        r.run_busy_expect(Mimica::LOWER_REQUEST, "costas: LOWER busy");
        CHECK(r.cycle() == Mimica::RAISE_L_REQUEST, "costas: depois RAISE_L_REQUEST");
        CHECK(r.order[r.norder - 2] == M_LOWER_RF && r.order[r.norder - 1] == M_RAISE_LF, "costas: ordem: SLEEP_POSE, RAISE_LF");
        r.idle();
    }
    // --- alvo muda para BRACO_ESQ (pata esq) durante o WAVE_LF: LOWER_L, depois RAISE_L
    {
        Rig r(true); r.stand_up();
        r.send_n(net::G_OI, 3);
        for (int i = 0; i < 8; ++i) r.cycle();
        CHECK(r.send_n(net::G_BRACO_ESQ, 3) == Mimica::WAVE_REQUEST && r.sp.current() == M_WAVE_LF, "costas: durante o WAVE_LF o código continua 0xF9");
        r.run_busy_expect(Mimica::WAVE_REQUEST, "costas: WAVE_LF busy");
        CHECK(r.cycle() == Mimica::LOWER_L_REQUEST, "costas: primeiro LOWER_L");
        r.run_busy_expect(Mimica::LOWER_L_REQUEST, "costas: LOWER_LF busy");
        CHECK(r.cycle() == Mimica::RAISE_L_REQUEST, "costas: só depois RAISE_L");
        CHECK(r.order[r.norder - 3] == M_WAVE_LF && r.order[r.norder - 2] == M_LOWER_LF && r.order[r.norder - 1] == M_RAISE_LF,
              "costas: ordem: WAVE_LF, LOWER_LF, RAISE_LF");
        r.idle();
    }
    // --- link perdido: a baixada certa para cada lado
    {
        Rig r(true); r.stand_up();
        r.send_n(net::G_BRACO_DIR, 3); r.idle(); r.cycle();
        CHECK(r.m.pose() == Mimica::POSE_RAISED_R, "costas: pré: pose R");
        r.linked = false;
        CHECK(r.cycle() == Mimica::LOWER_REQUEST, "costas: link perdido com pose R → LOWER_REQUEST");
        r.idle();
        CHECK(r.order[r.norder - 1] == M_LOWER_RF && r.starts[M_LOWER_LF] == 0, "costas: link perdido com pose R baixa com M_LOWER_RF");
    }
    {
        Rig r(true); r.stand_up();
        r.send_n(net::G_BRACO_ESQ, 3); r.idle(); r.cycle();
        CHECK(r.m.pose() == Mimica::POSE_RAISED_L, "costas: pré: pose L");
        r.linked = false;
        CHECK(r.cycle() == Mimica::LOWER_L_REQUEST, "costas: link perdido com pose L → LOWER_L_REQUEST");
        r.idle();
        CHECK(r.order[r.norder - 1] == M_LOWER_LF && r.starts[M_LOWER_RF] == 0, "costas: link perdido com pose L baixa com M_LOWER_LF");
    }
    // --- link perdido no meio do WAVE_LF: o WAVE termina (nunca STOP) e baixa com LOWER_L
    {
        Rig r(true); r.stand_up();
        r.send_n(net::G_OI, 3);
        for (int i = 0; i < 8; ++i) r.cycle();
        r.linked = false;
        r.run_busy_expect(Mimica::WAVE_REQUEST, "costas: WAVE_LF busy com link perdido");
        CHECK(r.sp.last_completed() == M_WAVE_LF, "costas: WAVE_LF completou");
        CHECK(r.cycle() == Mimica::LOWER_L_REQUEST, "costas: link perdido após WAVE_LF → LOWER_L_REQUEST");
        r.idle();
    }
    // --- cortes da segurança (stop_after_step): a baixada do lado certo
    {
        Rig r(true); r.stand_up();
        r.send_n(net::G_BRACO_DIR, 3);
        r.sp.stop_after_step();
        r.idle();
        r.linked = false;
        CHECK(r.cycle() == Mimica::LOWER_REQUEST, "costas: RAISE_RF cortado → LOWER_REQUEST");
        r.idle();
        CHECK(r.order[r.norder - 1] == M_LOWER_RF, "costas: baixou com M_LOWER_RF");
    }
    {
        Rig r(true); r.stand_up();
        r.send_n(net::G_OI, 3);
        for (int i = 0; i < 8; ++i) r.cycle();
        r.sp.stop_after_step();
        r.idle();
        CHECK(r.sp.last_completed() == M_STAND, "costas: WAVE_LF cortado não conta como concluído");
        r.linked = false;
        CHECK(r.cycle() == Mimica::LOWER_L_REQUEST, "costas: WAVE_LF cortado → LOWER_L_REQUEST");
        r.idle();
        CHECK(r.order[r.norder - 1] == M_LOWER_LF && r.starts[M_LOWER_RF] == 0, "costas: baixou com M_LOWER_LF");
    }
}

int main() {
    link_tests();
    mimica_tests();
    costas_tests();
    if (fails) { std::printf("mimica: %d falhas\n", fails); return 1; }
    std::printf("mimica: 0 falhas\n");
    return 0;
}
