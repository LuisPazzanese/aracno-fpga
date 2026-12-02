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

    // gesto fora de 0..5 (G_DANCA é o último válido) vira neutro; o 5 passa (testado no seq 7 abaixo)
    make_pkt(b, "AJG1", 6, 6, 80, 1);
    peer.send_to(lo, PORT, b, 12);
    link.poll(120);
    CHECK(link.last().seq == 6 && link.last().gesture == net::G_NEUTRO, "gesto > 5 vira G_NEUTRO");

    // seq 7 aceito; 6 (atrasado) e 7 (repetido) descartados
    uint32_t d0 = link.drops();
    make_pkt(b, "AJG1", 7, net::G_DANCA, 90, 1); peer.send_to(lo, PORT, b, 12);
    link.poll(140);
    CHECK(link.last().seq == 7 && link.last().gesture == net::G_DANCA, "seq 7 aceito");
    make_pkt(b, "AJG1", 6, net::G_BRACO_ESQ, 90, 1); peer.send_to(lo, PORT, b, 12);
    make_pkt(b, "AJG1", 7, net::G_BRACO_ESQ, 90, 1); peer.send_to(lo, PORT, b, 12);
    link.poll(150);
    CHECK(link.last().seq == 7 && link.last().gesture == net::G_DANCA && link.drops() == d0 + 2, "seq 6 e 7 repetidos descartados");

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
    int sleeps;            // vezes que o main chamou Spider::sleep()
    uint32_t last_person;  // instante do último pacote novo com pessoa (flags bit0) e link ok
    uint32_t lie_t;        // instante do último start de M_LIE_DOWN

    // sleep_ms > 0: standby (a aranha começa dormindo, como o main: Spider::sleep() logo depois do arm_dark); 0 = em pé ao ligar, como sempre.
    explicit Rig(bool costas_ = false, uint32_t sleep_ms = 0) : m(30, costas_, sleep_ms), linked(true), t(10000), norder(0), wave_busy_cycles(0), costas(costas_),
                                                               sleeps(0), last_person(0), lie_t(0) {
        pwm.init(&regs);
        sp.attach(&pwm);
        g.seq = 0; g.gesture = net::G_NEUTRO; g.conf = 0; g.flags = 0;
        std::memset(starts, 0, sizeof starts);
        if (sleep_ms) sp.sleep();
    }

    void started(Motion mo, uint8_t reps) {
        if (sp.busy()) return;
        if (sp.start(mo, reps, t)) { ++starts[mo]; if (norder < 64) order[norder++] = mo; if (mo == M_LIE_DOWN) lie_t = t; }
    }

    // Um ciclo do laço de 20 ms: cérebro → despacho do main → settle → tick. Devolve o código do cérebro.
    uint8_t cycle() {
        Cmd c = m.next(sp, g, linked, t);
        if (sp.aborted()) sp.wake();   // main: escalonado, uma perna por tick
        else switch (c.action) {
            case Mimica::STAND_REQUEST:  if (!sp.busy() && sp.current() != M_STAND) started(M_STAND, 1); break;
            case Mimica::RAISE_L_REQUEST: started(M_RAISE_LF, 1); break;
            case Mimica::RAISE_R_REQUEST: started(M_RAISE_RF, 1); break;
            case Mimica::WAVE_REQUEST:    started(M_WAVE, 1); break;
            case Mimica::WAVE_L_REQUEST:  started(M_WAVE_LF, 1); break;
            case Mimica::DANCE_REQUEST:   started(M_DANCE, 1); break;
            case Mimica::LOWER_REQUEST:   started(M_LOWER_RF, 1); break;
            case Mimica::LOWER_L_REQUEST: started(M_LOWER_LF, 1); break;
            case Mimica::SLEEP_REQUEST:   // main: M_LIE_DOWN com o stepper ocioso; concluído, Spider::sleep()
                if (!sp.busy()) {
                    if (sp.last_completed() != M_LIE_DOWN) started(M_LIE_DOWN, 1);
                    else if (!sp.asleep()) { sp.sleep(); ++sleeps; }
                }
                break;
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
        if ((flags & 1u) && linked) last_person = t;
        return cycle();
    }
    // `cycles` ciclos do laço; a cada `every` ciclos chega um pacote novo (every = 0: nenhum). Devolve o último código.
    uint8_t run(int cycles, uint8_t gesture, uint8_t conf, uint8_t flags, int every = 5) {
        uint8_t c = STOP;
        for (int i = 0; i < cycles; ++i) c = (every && i % every == 0) ? send(gesture, conf, flags) : cycle();
        return c;
    }
    uint8_t quiet(int cycles) { return run(cycles, net::G_NEUTRO, 0, 0); }   // o Pi não vê ninguém: pacote sem pessoa a 10 Hz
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

    // --- oi ×3 → WAVE uma vez (1 start, 12 passos com os 3 balanços), 0xF9 durante todo o movimento, depois LOWER (M_LOWER_RF, nunca M_SLEEP_POSE); sem novo WAVE com o gesto mantido
    {
        Rig r; r.stand_up();
        CHECK(r.send(net::G_OI_ESQ) == STOP && r.send(net::G_OI_ESQ) == STOP, "2 oi: ainda nada");
        CHECK(r.send(net::G_OI_ESQ) == Mimica::WAVE_REQUEST, "3º oi → WAVE_REQUEST");
        CHECK(r.sp.busy() && r.sp.current() == M_WAVE, "M_WAVE disparado");
        CHECK(r.sp.step_count() == 12, "um único start do M_WAVE já traz preparo, balanço, aceno e 3 balanços do quadril (12 passos)");
        r.run_busy_expect(Mimica::WAVE_REQUEST, "WAVE busy (nunca STOP)");
        CHECK(r.sp.last_completed() == M_WAVE, "o WAVE completou (STOP não o cortou)");
        CHECK(r.wave_busy_cycles >= 12, "WAVE ocupou >= 12 ciclos do laço (12 passos num único start)");
        CHECK(r.m.pose() == Mimica::POSE_STAND, "pose() derivada ainda STAND com a RF no ar");
        CHECK(r.cycle() == Mimica::LOWER_REQUEST, "após o WAVE: LOWER_REQUEST (antes de qualquer outro pedido)");
        r.run_busy_expect(Mimica::LOWER_REQUEST, "LOWER busy");
        for (int i = 0; i < 200; ++i) r.cycle();
        CHECK(r.starts[M_WAVE] == 1 && r.starts[M_LOWER_RF] == 1 && r.starts[M_SLEEP_POSE] == 0, "um WAVE e um LOWER (M_LOWER_RF) enquanto o oi continua");
        // soltar o oi re-arma
        r.send_n(net::G_NEUTRO, 3, 0, 0);
        r.idle();
        CHECK(r.send_n(net::G_OI_ESQ, 3) == Mimica::WAVE_REQUEST && r.starts[M_WAVE] == 2, "novo oi após neutro → 2º WAVE");
        r.idle();
    }

    // --- acena logo após braço levantado: LOWER e DEPOIS WAVE
    {
        Rig r; r.stand_up();
        r.send_n(net::G_BRACO_ESQ, 3); r.idle(); r.cycle();
        CHECK(r.m.pose() == Mimica::POSE_RAISED_R, "pré: pose R");
        r.send(net::G_OI_ESQ); r.send(net::G_OI_ESQ);
        CHECK(r.send(net::G_OI_ESQ) == Mimica::LOWER_REQUEST, "oi com pose R → LOWER_REQUEST");
        r.run_busy_expect(Mimica::LOWER_REQUEST, "LOWER busy");
        CHECK(r.cycle() == Mimica::WAVE_REQUEST, "depois do LOWER → WAVE_REQUEST");
        CHECK(r.order[r.norder - 2] == M_LOWER_RF && r.order[r.norder - 1] == M_WAVE, "ordem: SLEEP_POSE, WAVE");
        r.idle();
    }

    // --- alvo muda para BRACO_DIR durante o WAVE: primeiro LOWER, só depois RAISE_L
    {
        Rig r; r.stand_up();
        r.send_n(net::G_OI_ESQ, 3);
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
        CHECK(r.send(net::G_BRACO_DIR) == STOP && r.send(net::G_BRACO_DIR) == STOP && r.send(net::G_OI_ESQ) == STOP, "idem com oi no fim");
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
    // --- oi ×3 → M_WAVE_LF (não M_WAVE) com 0xF5 (WAVE_L_REQUEST) durante os 12 passos; depois LOWER_L_REQUEST (LF no ar), nunca LOWER_REQUEST
    {
        Rig r(true); r.stand_up();
        CHECK(r.send(net::G_OI_ESQ) == STOP && r.send(net::G_OI_ESQ) == STOP, "costas: 2 oi: ainda nada");
        CHECK(r.send(net::G_OI_ESQ) == Mimica::WAVE_L_REQUEST, "costas: 3º oi → WAVE_L_REQUEST");
        CHECK(r.sp.busy() && r.sp.current() == M_WAVE_LF && r.starts[M_WAVE] == 0, "costas: oi dispara M_WAVE_LF, não M_WAVE");
        r.run_busy_expect(Mimica::WAVE_L_REQUEST, "costas: WAVE_LF busy (nunca STOP)");
        CHECK(r.sp.last_completed() == M_WAVE_LF, "costas: o WAVE_LF completou");
        CHECK(r.wave_busy_cycles >= 12, "costas: WAVE_LF ocupou >= 12 ciclos do laço (12 passos num único start)");
        CHECK(r.m.pose() == Mimica::POSE_STAND, "costas: pose() derivada ainda STAND com a LF no ar");
        CHECK(r.cycle() == Mimica::LOWER_L_REQUEST, "costas: após o WAVE_LF: LOWER_L_REQUEST");
        CHECK(r.sp.busy() && r.sp.current() == M_LOWER_LF, "costas: baixa com M_LOWER_LF");
        r.run_busy_expect(Mimica::LOWER_L_REQUEST, "costas: LOWER_LF busy");
        for (int i = 0; i < 200; ++i) r.cycle();
        CHECK(r.starts[M_WAVE_LF] == 1 && r.starts[M_LOWER_LF] == 1 && r.starts[M_LOWER_RF] == 0 && r.starts[M_WAVE] == 0,
              "costas: um WAVE_LF e um LOWER_LF enquanto o oi continua");
        r.send_n(net::G_NEUTRO, 3, 0, 0);
        r.idle();
        CHECK(r.send_n(net::G_OI_ESQ, 3) == Mimica::WAVE_L_REQUEST && r.starts[M_WAVE_LF] == 2, "costas: novo oi após neutro → 2º WAVE_LF");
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
        r.send_n(net::G_OI_ESQ, 3);
        for (int i = 0; i < 8; ++i) r.cycle();
        CHECK(r.send_n(net::G_BRACO_ESQ, 3) == Mimica::WAVE_L_REQUEST && r.sp.current() == M_WAVE_LF, "costas: durante o WAVE_LF o código continua 0xF5 (WAVE_L_REQUEST)");
        r.run_busy_expect(Mimica::WAVE_L_REQUEST, "costas: WAVE_LF busy");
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
        r.send_n(net::G_OI_ESQ, 3);
        for (int i = 0; i < 8; ++i) r.cycle();
        r.linked = false;
        r.run_busy_expect(Mimica::WAVE_L_REQUEST, "costas: WAVE_LF busy com link perdido");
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
        r.send_n(net::G_OI_ESQ, 3);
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

// ---------------------------------------------------------------------------------------------------------------
// (c) Standby: dorme → só o "oi" acorda → boot completo + aceno → sem pessoa deita e desliga → novo "oi" acorda de novo

static const uint32_t SL = 15000;   // --dorme-s 15

static bool servos_off(Rig& r) {
    for (int c = 0; c < 18; ++c) if (r.regs.reg[c][3] != 1 || !r.pwm.aborted(c)) return false;
    return true;
}

// Acorda com 3 pacotes de `gesture` e sobe: devolve o código do ciclo em que o boot termina (WAVE_REQUEST se ela vai acenar).
static uint8_t boot_with(Rig& r, uint8_t gesture, uint8_t conf, uint8_t flags) {
    uint8_t c = 0;
    int k = 0;
    do { c = r.send(gesture, conf, flags); } while (c == Mimica::STAND_REQUEST && k++ < 4000);
    return c;
}

static void standby_tests() {
    // --- começa dormindo: braços e neutro são ignorados; nada se move; servos soltos; pose AJS1 = 3
    {
        Rig r(false, SL);
        CHECK(r.m.state() == Mimica::DORMINDO && r.m.pose() == 3 && r.sp.asleep() && servos_off(r), "começa DORMINDO: pose 3, servos soltos");
        CHECK(r.cycle() == STOP, "dormindo: STOP");
        uint8_t bad = 0;
        for (int i = 0; i < 12; ++i) if (r.send(net::G_BRACO_DIR) != STOP) bad = 1;   // 12 seguidos: o debounce estabiliza o alvo no braço
        for (int i = 0; i < 12; ++i) if (r.send(net::G_BRACO_ESQ) != STOP) bad = 1;
        for (int i = 0; i < 12; ++i) if (r.send(net::G_NEUTRO, 0, 0) != STOP) bad = 1;
        CHECK(!bad && r.norder == 0 && r.m.state() == Mimica::DORMINDO && r.sp.asleep() && servos_off(r), "dormindo: braços (e neutro) ignorados, nada dispara, servos continuam soltos");
        CHECK(r.send(net::G_OI_ESQ) == STOP && r.send(net::G_OI_ESQ) == STOP && r.m.state() == Mimica::DORMINDO, "2 oi: ainda dormindo");
        CHECK(r.send(net::G_BRACO_DIR) == STOP && r.send(net::G_OI_ESQ) == STOP && r.send(net::G_OI_ESQ) == STOP && r.m.state() == Mimica::DORMINDO, "oi interrompido por braço: não acorda");
        CHECK(r.send(net::G_OI_ESQ) == Mimica::STAND_REQUEST, "3 oi seguidos acordam: STAND_REQUEST");
        CHECK(r.m.state() == Mimica::ACORDANDO && r.m.pose() == 4 && r.sp.busy() && r.sp.current() == M_STAND && !r.sp.asleep(), "acordando: pose 4, M_STAND disparado (boot completo), servos religados pelo STAND");
    }
    // --- oi acorda, levanta (M_STAND) e JÁ ACENA (WAVE), baixa (LOWER); o oi mantido não acena de novo
    {
        Rig r(false, SL);
        r.send_n(net::G_OI_ESQ, 2);
        uint8_t c = boot_with(r, net::G_OI_ESQ, 90, 1);
        CHECK(c == Mimica::WAVE_REQUEST, "fim do boot: WAVE_REQUEST (aceno de boot)");
        CHECK(r.sp.busy() && r.sp.current() == M_WAVE && r.m.state() == Mimica::ATIVA && r.m.pose() == Mimica::POSE_STAND, "ATIVA e M_WAVE disparado");
        r.run_busy_expect(Mimica::WAVE_REQUEST, "WAVE busy");
        CHECK(r.cycle() == Mimica::LOWER_REQUEST, "depois do WAVE: LOWER_REQUEST");
        r.run_busy_expect(Mimica::LOWER_REQUEST, "LOWER busy");
        r.send_n(net::G_OI_ESQ, 40);   // o oi continua: nada de novo aceno
        CHECK(r.norder == 3 && r.order[0] == M_STAND && r.order[1] == M_WAVE && r.order[2] == M_LOWER_RF, "ordem: STAND, WAVE, LOWER_RF");
        CHECK(r.starts[M_WAVE] == 1 && r.m.state() == Mimica::ATIVA, "um único aceno com o oi mantido");
    }
    // --- o oi parou durante o boot (só pacotes neutros desde o 3º oi): ela liga e já responde mesmo assim; o gesto do boot não conta de novo
    {
        Rig r(false, SL);
        r.send_n(net::G_OI_ESQ, 3);
        uint8_t c = boot_with(r, net::G_NEUTRO, 0, 1);
        CHECK(c == Mimica::WAVE_REQUEST, "oi parou durante o boot: WAVE_REQUEST mesmo assim");
        r.run_busy_expect(Mimica::WAVE_REQUEST, "WAVE busy");
        CHECK(r.sp.last_completed() == M_WAVE, "o aceno de boot completou");
        CHECK(r.cycle() == Mimica::LOWER_REQUEST, "e baixa");
        r.idle();
        CHECK(r.norder == 3 && r.order[1] == M_WAVE && r.order[2] == M_LOWER_RF && r.starts[M_WAVE] == 1, "ordem: STAND, WAVE, LOWER_RF (um aceno só)");
        for (int i = 0; i < 100; ++i) r.send(net::G_NEUTRO, 0, 1);
        CHECK(r.starts[M_WAVE] == 1, "sem novo aceno");
    }
    // --- link perdido durante o boot: sem aceno; link perdido e voltou durante o boot: idem
    {
        Rig r(false, SL);
        r.send_n(net::G_OI_ESQ, 3);
        for (int i = 0; i < 10; ++i) r.send(net::G_NEUTRO, 0, 1);
        r.linked = false;
        uint8_t c = 0;
        int k = 0;
        do { c = r.send(net::G_NEUTRO, 0, 1); } while (c == Mimica::STAND_REQUEST && k++ < 4000);
        CHECK(c == STOP && r.m.state() == Mimica::ATIVA && r.starts[M_WAVE] == 0, "link perdido durante o boot: sem aceno");
        r.idle();
        r.linked = true;
        for (int i = 0; i < 30; ++i) r.send(net::G_OI_ESQ);
        CHECK(r.starts[M_WAVE] == 1 && r.norder >= 2, "o aceno de boot não fica guardado: só um oi novo (≥ 3 pacotes) acena");
    }
    {
        Rig r(false, SL);
        r.send_n(net::G_OI_ESQ, 3);
        for (int i = 0; i < 10; ++i) r.send(net::G_NEUTRO, 0, 1);
        r.linked = false; r.send(net::G_NEUTRO, 0, 1); r.linked = true;   // piscou durante o boot
        uint8_t c = boot_with(r, net::G_NEUTRO, 0, 1);
        CHECK(c == STOP && r.starts[M_WAVE] == 0, "link piscou durante o boot: sem aceno");
        r.idle();
    }
    // --- sem pessoa por 15 s (a partir do último pacote COM pessoa): fica em pé, baixa a pata se preciso, deita (M_LIE_DOWN), desliga os servos e volta a dormir
    {
        Rig r(false, SL);
        r.send_n(net::G_OI_ESQ, 3);
        uint8_t c = boot_with(r, net::G_OI_ESQ, 90, 1);
        CHECK(c == Mimica::WAVE_REQUEST, "pré: boot + aceno");
        r.run_busy_expect(Mimica::WAVE_REQUEST, "WAVE busy");
        r.cycle(); r.run_busy_expect(Mimica::LOWER_REQUEST, "LOWER busy");
        // pessoa presente (mesmo parada) a cada 100 ms: não dorme, nem em 40 s
        r.run(2000, net::G_NEUTRO, 0, 1);
        CHECK(r.m.state() == Mimica::ATIVA && r.starts[M_LIE_DOWN] == 0 && r.m.pose() == Mimica::POSE_STAND, "com pessoa (flags bit0) nunca dorme");
        // ausência medida a partir do último pacote com pessoa (o tempo vem do relógio do laço)
        const uint32_t t_gone = r.t;
        bool seen_deitando = false, pose5 = false;
        for (int i = 0; i < 1200 && !r.sleeps; ++i) {
            if (i % 5 == 0) r.send(net::G_NEUTRO, 0, 0); else r.cycle();
            if (r.m.state() == Mimica::DEITANDO) { seen_deitando = true; if (r.m.pose() == 5) pose5 = true; }
        }
        CHECK(seen_deitando && pose5, "DEITANDO (pose AJS1 5)");
        CHECK(r.starts[M_LIE_DOWN] == 1 && r.order[r.norder - 1] == M_LIE_DOWN, "último movimento: M_LIE_DOWN");
        CHECK(r.lie_t - r.last_person >= SL && r.lie_t - t_gone >= SL - 200, "só deita depois de 15 s sem pessoa");
        CHECK(r.lie_t - r.last_person < SL + 300, "e deita logo depois dos 15 s");
        CHECK(r.sleeps == 1, "Spider::sleep() chamado uma vez");
        r.cycle();
        CHECK(r.m.state() == Mimica::DORMINDO && r.m.pose() == 3 && r.sp.asleep() && servos_off(r) && !r.sp.busy(), "dormindo de novo: pose 3, servos soltos");
        // novo oi acorda de novo: boot completo (2º M_STAND) e aceno
        CHECK(r.send(net::G_OI_ESQ) == STOP && r.send(net::G_OI_ESQ) == STOP && r.m.state() == Mimica::DORMINDO, "dormindo de novo: 2 oi ainda nada");
        CHECK(r.send(net::G_OI_ESQ) == Mimica::STAND_REQUEST && r.m.state() == Mimica::ACORDANDO && r.sp.current() == M_STAND && !r.sp.asleep(), "3º oi acorda de novo");
        c = boot_with(r, net::G_OI_ESQ, 90, 1);
        CHECK(c == Mimica::WAVE_REQUEST, "2º boot termina com aceno");
        r.run_busy_expect(Mimica::WAVE_REQUEST, "WAVE busy");
        r.cycle(); r.run_busy_expect(Mimica::LOWER_REQUEST, "LOWER busy");
        CHECK(r.starts[M_STAND] == 2 && r.starts[M_WAVE] == 2 && r.starts[M_LOWER_RF] == 2 && r.starts[M_LIE_DOWN] == 1 && r.m.state() == Mimica::ATIVA, "2º ciclo completo: STAND, WAVE, LOWER");
        // pose AJS1 em ATIVA: 0 em pé, 1 pata esq no ar, 2 pata dir no ar
        CHECK(r.m.pose() == 0, "ATIVA em pé: pose 0");
        r.send_n(net::G_BRACO_DIR, 3); r.idle(); r.cycle();
        CHECK(r.m.pose() == 1, "ATIVA pata esq no ar: pose 1");
        r.send_n(net::G_BRACO_ESQ, 3); r.idle(); r.cycle(); r.idle(); r.cycle();
        CHECK(r.m.pose() == 2, "ATIVA pata dir no ar: pose 2");
    }
    // --- sem pessoa com a pata no ar: baixa ANTES de deitar (sleep_after curto: a ausência já passou do limite quando o RAISE termina)
    {
        Rig r(false, 200);
        r.send_n(net::G_OI_ESQ, 3);
        uint8_t c = boot_with(r, net::G_OI_ESQ, 90, 1);
        CHECK(c == Mimica::WAVE_REQUEST, "pré: boot + aceno");
        for (int k = 0; r.sp.busy() && k < 2000; ++k) r.send(net::G_NEUTRO, 0, 1);   // pessoa presente a cada ciclo: a ausência não corre
        for (int k = 0; (r.sp.busy() || r.m.state() != Mimica::ATIVA || r.sp.last_completed() != M_LOWER_RF) && k < 2000; ++k) r.send(net::G_NEUTRO, 0, 1);
        CHECK(r.sp.last_completed() == M_LOWER_RF && r.m.state() == Mimica::ATIVA && r.starts[M_LIE_DOWN] == 0, "pré: em pé, ATIVA");
        CHECK(r.send_n(net::G_BRACO_DIR, 3) == Mimica::RAISE_L_REQUEST && r.sp.current() == M_RAISE_LF, "pré: RAISE_LF em curso");
        r.run(400, net::G_NEUTRO, 0, 0, 1);   // a pessoa sumiu logo depois de levantar o braço
        bool ordered = r.norder >= 6 && r.order[r.norder - 3] == M_RAISE_LF && r.order[r.norder - 2] == M_LOWER_LF && r.order[r.norder - 1] == M_LIE_DOWN;
        CHECK(ordered && r.starts[M_LIE_DOWN] == 1 && r.sleeps == 1, "pata no ar e sem pessoa: LOWER_LF antes do M_LIE_DOWN, só então deita e dorme");
        CHECK(r.m.state() == Mimica::DORMINDO && servos_off(r), "dormindo com a pata no chão");
    }
    // --- link perdido dormindo: continua dormindo (o pacote velho do oi não acorda quando o link volta)
    {
        Rig r(false, SL);
        r.linked = false;
        for (int i = 0; i < 40; ++i) r.send(net::G_OI_ESQ);
        CHECK(r.m.state() == Mimica::DORMINDO && r.norder == 0 && r.sp.asleep() && servos_off(r), "link caído: oi não acorda");
        r.linked = true;
        for (int i = 0; i < 20; ++i) r.cycle();
        CHECK(r.m.state() == Mimica::DORMINDO && r.norder == 0, "link volta com o pacote velho: continua dormindo");
        CHECK(r.send_n(net::G_OI_ESQ, 3) == Mimica::STAND_REQUEST, "3 oi novos acordam");
    }
    // --- link caído com pacotes "com pessoa" (velhos) não zera a ausência: dorme depois de 15 s
    {
        Rig r(false, SL);
        r.send_n(net::G_OI_ESQ, 3);
        boot_with(r, net::G_OI_ESQ, 90, 1);
        r.run_busy_expect(Mimica::WAVE_REQUEST, "WAVE busy");
        r.cycle(); r.idle();
        r.linked = false;
        r.run(1000, net::G_NEUTRO, 90, 1);
        CHECK(r.sleeps == 1 && r.m.state() == Mimica::DORMINDO && r.starts[M_LIE_DOWN] == 1, "link caído: pacotes com pessoa não valem; dorme");
    }
    // --- tombo: dormindo continua dormindo (servos soltos); ATIVA volta a ACORDANDO e levanta de novo SEM acenar; DEITANDO idem
    {
        Rig r(false, SL);
        r.sp.abort_now();
        CHECK(r.m.next(r.sp, r.g, r.linked, r.t).action == STOP, "dormindo + aborted → STOP");
        int k = 0;
        while (r.sp.aborted() && k++ < 200) r.cycle();
        for (int i = 0; i < 20; ++i) r.cycle();
        CHECK(!r.sp.aborted() && r.sp.asleep() && servos_off(r) && r.m.state() == Mimica::DORMINDO && r.norder == 0, "tombo dormindo: continua dormindo, servos soltos, nada dispara");
        CHECK(r.send_n(net::G_OI_ESQ, 3) == Mimica::STAND_REQUEST, "e o oi ainda acorda");
    }
    {
        Rig r(false, SL);
        r.send_n(net::G_OI_ESQ, 3);
        boot_with(r, net::G_OI_ESQ, 90, 1);
        r.run_busy_expect(Mimica::WAVE_REQUEST, "WAVE busy");
        r.cycle(); r.idle();
        r.sp.abort_now();
        CHECK(r.m.next(r.sp, r.g, r.linked, r.t).action == STOP && r.m.state() == Mimica::ACORDANDO && r.m.pose() == 4, "tombo ATIVA → ACORDANDO (pose 4), STOP");
        int k = 0;
        while (r.sp.aborted() && k++ < 200) r.cycle();
        uint8_t c = boot_with(r, net::G_OI_ESQ, 90, 1);
        CHECK(c != Mimica::WAVE_REQUEST && r.starts[M_STAND] == 2 && r.starts[M_WAVE] == 1 && r.m.state() == Mimica::ATIVA, "depois do tombo levanta de novo e não acena (o aceno de boot é só do oi que acorda)");
        r.idle();
        CHECK(r.starts[M_WAVE] == 1, "ainda um único aceno");
    }
    {
        Rig r(false, SL);
        r.send_n(net::G_OI_ESQ, 3);
        boot_with(r, net::G_OI_ESQ, 90, 1);
        r.run_busy_expect(Mimica::WAVE_REQUEST, "WAVE busy");
        r.cycle(); r.idle();
        int k = 0;
        while (r.m.state() != Mimica::DEITANDO && k++ < 2000) { if (k % 5 == 0) r.send(net::G_NEUTRO, 0, 0); else r.cycle(); }
        CHECK(r.m.state() == Mimica::DEITANDO && r.sp.busy() && r.sp.current() == M_LIE_DOWN, "DEITANDO com M_LIE_DOWN em curso");
        r.sp.abort_now();
        CHECK(r.m.next(r.sp, r.g, r.linked, r.t).action == STOP && r.m.state() == Mimica::ACORDANDO, "tombo DEITANDO → ACORDANDO");
        k = 0;
        while (r.sp.aborted() && k++ < 200) r.cycle();
        for (k = 0; r.m.state() != Mimica::ATIVA && k < 4000; ++k) r.send(net::G_NEUTRO, 0, 0);
        r.idle();
        CHECK(r.m.state() == Mimica::ATIVA && r.starts[M_STAND] == 2 && r.sleeps == 0 && !r.sp.asleep() && r.starts[M_WAVE] == 1, "levantou de novo (2º M_STAND), sem dormir e sem acenar");
    }
    // --- --dorme-s 0 (sleep_after_ms = 0): nunca dorme e começa em pé, como sempre
    {
        Rig r(false, 0);
        CHECK(r.m.state() == Mimica::ATIVA && !r.sp.asleep() && r.m.pose() == Mimica::POSE_STAND, "sem standby: começa ATIVA, em pé");
        CHECK(r.cycle() == Mimica::STAND_REQUEST && r.sp.current() == M_STAND, "e levanta ao ligar");
        r.stand_up();
        CHECK(r.m.state() == Mimica::ATIVA && r.starts[M_WAVE] == 0, "sem standby: nenhum aceno de boot");
        r.quiet(5000);   // 100 s sem pessoa
        CHECK(r.m.state() == Mimica::ATIVA && r.starts[M_LIE_DOWN] == 0 && r.norder == 1 && !r.sp.asleep(), "sem standby: sem pessoa por 100 s não deita");
    }
    // --- --costas com standby: M_WAVE_LF no aceno de boot, M_LOWER_LF, depois deita
    {
        Rig r(true, SL);
        r.send_n(net::G_OI_ESQ, 3);
        uint8_t c = boot_with(r, net::G_OI_ESQ, 90, 1);
        CHECK(c == Mimica::WAVE_L_REQUEST && r.sp.current() == M_WAVE_LF, "costas: aceno de boot com M_WAVE_LF");
        r.run_busy_expect(Mimica::WAVE_L_REQUEST, "costas: WAVE_LF busy");
        CHECK(r.cycle() == Mimica::LOWER_L_REQUEST, "costas: LOWER_L_REQUEST");
        r.run_busy_expect(Mimica::LOWER_L_REQUEST, "costas: LOWER_LF busy");
        r.quiet(1200);
        CHECK(r.norder == 4 && r.order[0] == M_STAND && r.order[1] == M_WAVE_LF && r.order[2] == M_LOWER_LF && r.order[3] == M_LIE_DOWN, "costas: STAND, WAVE_LF, LOWER_LF, LIE_DOWN");
        CHECK(r.starts[M_WAVE] == 0 && r.starts[M_LOWER_RF] == 0 && r.sleeps == 1 && r.m.state() == Mimica::DORMINDO && servos_off(r), "costas: dormindo, sem usar os movimentos da RF");
    }
    // --- link ok mas o MESMO pacote repetido (seq parado, flags com pessoa) por > 15 s: só pacote NOVO zera a ausência → deita
    {
        Rig r(false, SL);
        r.send_n(net::G_OI_ESQ, 3);
        boot_with(r, net::G_OI_ESQ, 90, 1);
        r.run_busy_expect(Mimica::WAVE_REQUEST, "WAVE busy");
        r.cycle(); r.idle();
        r.send(net::G_NEUTRO, 0, 1);   // último pacote novo, com pessoa
        CHECK(r.linked && r.m.state() == Mimica::ATIVA && r.sleeps == 0, "pré: ATIVA, link ok");
        for (int i = 0; i < 900 && !r.sleeps; ++i) r.cycle();   // 18 s sem seq novo
        r.cycle();   // o cérebro vê asleep() e passa a DORMINDO
        CHECK(r.sleeps == 1 && r.starts[M_LIE_DOWN] == 1 && r.m.state() == Mimica::DORMINDO && r.lie_t - r.last_person >= SL,
              "link ok com o mesmo pacote repetido > 15 s: deita e dorme (não conta como presença)");
    }
    // --- alvo de braço estável com a pata no ar e ausência acima do limite: NÃO dorme (a regra exige pose em pé)
    {
        Rig r(false, SL);
        r.send_n(net::G_OI_ESQ, 3);
        boot_with(r, net::G_OI_ESQ, 90, 1);
        r.run_busy_expect(Mimica::WAVE_REQUEST, "WAVE busy");
        r.cycle(); r.idle();
        CHECK(r.send_n(net::G_BRACO_DIR, 3) == Mimica::RAISE_L_REQUEST, "pré: RAISE_LF");
        r.idle(); r.cycle();
        CHECK(r.m.pose() == Mimica::POSE_RAISED_L && r.m.target() == net::G_BRACO_DIR, "pré: pata esq no ar, alvo braço dir estável");
        for (int i = 0; i < 900; ++i) r.cycle();   // 18 s sem pacote novo: idle_ms > 15 s, alvo continua o braço
        CHECK(r.m.idle_ms() >= SL, "ausência acima do limite");
        CHECK(r.m.state() == Mimica::ATIVA && r.m.pose() == Mimica::POSE_RAISED_L && r.starts[M_LIE_DOWN] == 0 && r.sleeps == 0 && !r.sp.asleep(),
              "pata no ar com o alvo ainda no braço: não deita nem dorme");
    }
}

// ---------------------------------------------------------------------------------------------------------------
// (d) Lado do aceno: espelho dos dois ois (G_OI = mão direita → pata ESQ; G_OI_ESQ = mão esquerda → pata DIR; --costas inverte), troca de mão

static void oi_side_tests() {
    // --- sem costas: G_OI → M_WAVE_LF (WAVE_L_REQUEST) e baixa com LOWER_L; G_OI_ESQ → M_WAVE (WAVE_REQUEST) e baixa com LOWER
    {
        Rig r; r.stand_up();
        CHECK(r.send(net::G_OI) == STOP && r.send(net::G_OI) == STOP, "oi: 2 pacotes ainda nada");
        CHECK(r.send(net::G_OI) == Mimica::WAVE_L_REQUEST, "oi (mão direita) ×3 → WAVE_L_REQUEST");
        CHECK(r.sp.busy() && r.sp.current() == M_WAVE_LF && r.starts[M_WAVE] == 0, "oi → M_WAVE_LF (pata ESQUERDA), não M_WAVE");
        r.run_busy_expect(Mimica::WAVE_L_REQUEST, "WAVE_LF busy (nunca STOP)");
        CHECK(r.cycle() == Mimica::LOWER_L_REQUEST, "depois do M_WAVE_LF: LOWER_L_REQUEST");
        r.run_busy_expect(Mimica::LOWER_L_REQUEST, "LOWER_LF busy");
        r.send_n(net::G_OI, 40);
        CHECK(r.starts[M_WAVE_LF] == 1 && r.starts[M_WAVE] == 0 && r.starts[M_LOWER_LF] == 1 && r.starts[M_LOWER_RF] == 0, "oi mantido: um aceno só");
        r.idle();
        // troca de mão: oi_esq ×3 acena de novo, agora com a outra pata (M_WAVE)
        CHECK(r.send_n(net::G_OI_ESQ, 3) == Mimica::WAVE_REQUEST && r.sp.current() == M_WAVE, "trocar de mão: oi_esq → WAVE_REQUEST (M_WAVE, pata DIREITA)");
        r.run_busy_expect(Mimica::WAVE_REQUEST, "WAVE busy");
        CHECK(r.cycle() == Mimica::LOWER_REQUEST, "depois do M_WAVE: LOWER_REQUEST");
        r.run_busy_expect(Mimica::LOWER_REQUEST, "LOWER busy");
        CHECK(r.norder == 5 && r.order[1] == M_WAVE_LF && r.order[2] == M_LOWER_LF && r.order[3] == M_WAVE && r.order[4] == M_LOWER_RF,
              "ordem: STAND, WAVE_LF, LOWER_LF, WAVE, LOWER_RF");
        r.idle();
        // e de volta: oi ×3 → M_WAVE_LF de novo
        CHECK(r.send_n(net::G_OI, 3) == Mimica::WAVE_L_REQUEST && r.starts[M_WAVE_LF] == 2, "voltar à 1ª mão: novo aceno com a pata esquerda");
        r.idle();
    }
    // --- trocar de mão DURANTE o aceno: termina o aceno, baixa e acena com a outra pata
    {
        Rig r; r.stand_up();
        r.send_n(net::G_OI, 3);
        for (int i = 0; i < 8; ++i) r.cycle();
        CHECK(r.send_n(net::G_OI_ESQ, 3) == Mimica::WAVE_L_REQUEST && r.sp.current() == M_WAVE_LF, "durante o M_WAVE_LF o código continua WAVE_L_REQUEST");
        r.run_busy_expect(Mimica::WAVE_L_REQUEST, "WAVE_LF busy");
        CHECK(r.cycle() == Mimica::LOWER_L_REQUEST, "primeiro LOWER_L");
        r.run_busy_expect(Mimica::LOWER_L_REQUEST, "LOWER_LF busy");
        CHECK(r.cycle() == Mimica::WAVE_REQUEST, "e acena com a outra pata (WAVE_REQUEST)");
        r.run_busy_expect(Mimica::WAVE_REQUEST, "WAVE busy");
        r.cycle(); r.idle();
        CHECK(r.order[r.norder - 4] == M_WAVE_LF && r.order[r.norder - 3] == M_LOWER_LF && r.order[r.norder - 2] == M_WAVE && r.order[r.norder - 1] == M_LOWER_RF, "ordem: WAVE_LF, LOWER_LF, WAVE, LOWER_RF");
    }
    // --- troca de mão que termina exatamente no 1º ciclo ocupado do aceno: o novo gesto não pode ser desarmado
    {
        Rig r; r.stand_up();
        r.send_n(net::G_BRACO_ESQ, 3); r.idle(); r.cycle();   // RF no ar
        CHECK(r.m.pose() == Mimica::POSE_RAISED_R, "pré: pose R");
        CHECK(r.send_n(net::G_OI, 3) == Mimica::LOWER_REQUEST && r.sp.current() == M_LOWER_RF, "oi ×3 com a RF no ar: LOWER_RF primeiro");
        r.send(net::G_OI_ESQ); r.send(net::G_OI_ESQ);   // 2 oi_esq durante o LOWER
        int k = 0;
        while (r.sp.busy() && r.sp.current() == M_LOWER_RF && k++ < 600) {   // roda até o ciclo em que o aceno LF acaba de começar (alvo ainda é OI)
            r.cycle();
            if (!r.sp.busy()) break;
        }
        CHECK(!r.sp.busy() && r.m.target() == net::G_OI, "LOWER_RF terminou e o alvo ainda é oi");
        CHECK(r.cycle() == Mimica::WAVE_L_REQUEST && r.sp.current() == M_WAVE_LF, "ciclo N: o alvo ainda é oi → aceno LF começa");
        CHECK(r.send(net::G_OI_ESQ) == Mimica::WAVE_L_REQUEST && r.m.target() == net::G_OI_ESQ, "ciclo N+1: 3º oi_esq vira o alvo, 1º ciclo ocupado do aceno");
        r.run_busy_expect(Mimica::WAVE_L_REQUEST, "WAVE_LF busy");
        CHECK(r.cycle() == Mimica::LOWER_L_REQUEST, "depois do aceno LF: LOWER_L");
        r.run_busy_expect(Mimica::LOWER_L_REQUEST, "LOWER_LF busy");
        CHECK(r.cycle() == Mimica::WAVE_REQUEST && r.sp.current() == M_WAVE && r.starts[M_WAVE] == 1, "depois do LOWER_L: 0xF9 e o aceno com a outra pata");
        r.run_busy_expect(Mimica::WAVE_REQUEST, "WAVE busy");
        r.cycle(); r.idle();
    }
    // --- --costas inverte os dois lados: G_OI → M_WAVE (RF), G_OI_ESQ → M_WAVE_LF (LF)
    {
        Rig r(true); r.stand_up();
        CHECK(r.send_n(net::G_OI, 3) == Mimica::WAVE_REQUEST && r.sp.current() == M_WAVE && r.starts[M_WAVE_LF] == 0, "costas: oi → WAVE_REQUEST (M_WAVE, pata DIREITA)");
        r.run_busy_expect(Mimica::WAVE_REQUEST, "costas: WAVE busy");
        CHECK(r.cycle() == Mimica::LOWER_REQUEST, "costas: depois do M_WAVE: LOWER_REQUEST");
        r.run_busy_expect(Mimica::LOWER_REQUEST, "costas: LOWER busy");
        r.idle();
        CHECK(r.send_n(net::G_OI_ESQ, 3) == Mimica::WAVE_L_REQUEST && r.sp.current() == M_WAVE_LF, "costas: oi_esq → WAVE_L_REQUEST (M_WAVE_LF, pata ESQUERDA)");
        r.run_busy_expect(Mimica::WAVE_L_REQUEST, "costas: WAVE_LF busy");
        CHECK(r.cycle() == Mimica::LOWER_L_REQUEST, "costas: depois do M_WAVE_LF: LOWER_L_REQUEST");
        r.idle();
    }
    // --- dormindo: os dois ois acordam, mas só 3 seguidos iguais (alternar as mãos não acorda)
    {
        Rig r(false, SL);
        bool woke = false;
        for (int i = 0; i < 12; ++i) if (r.send(i % 2 ? net::G_OI : net::G_OI_ESQ) != STOP) woke = true;
        CHECK(!woke && r.m.state() == Mimica::DORMINDO && r.norder == 0, "dormindo: oi e oi_esq alternados não acordam");
    }
    {   // acordar com G_OI: aceno de boot com a pata ESQUERDA; mantido, não repete
        Rig r(false, SL);
        CHECK(r.send_n(net::G_OI, 3) == Mimica::STAND_REQUEST && r.m.state() == Mimica::ACORDANDO, "oi acorda");
        uint8_t c = boot_with(r, net::G_OI, 90, 1);
        CHECK(c == Mimica::WAVE_L_REQUEST && r.sp.current() == M_WAVE_LF, "acordou com oi: aceno de boot com M_WAVE_LF");
        r.run_busy_expect(Mimica::WAVE_L_REQUEST, "WAVE_LF busy");
        CHECK(r.cycle() == Mimica::LOWER_L_REQUEST, "e baixa com LOWER_L");
        r.run_busy_expect(Mimica::LOWER_L_REQUEST, "LOWER_LF busy");
        r.send_n(net::G_OI, 40);
        CHECK(r.starts[M_WAVE_LF] == 1 && r.starts[M_WAVE] == 0, "oi mantido depois do boot: um aceno só");
        r.idle();
        // trocar de mão depois do boot: acena com a outra pata
        CHECK(r.send_n(net::G_OI_ESQ, 3) == Mimica::WAVE_REQUEST && r.starts[M_WAVE] == 1, "depois do boot, trocar de mão acena com a outra pata");
        r.idle();
    }
    {   // acordar com G_OI_ESQ: pata DIREITA; o lado é o do gesto que acordou, mesmo que o boot receba o outro
        Rig r(false, SL);
        CHECK(r.send_n(net::G_OI_ESQ, 3) == Mimica::STAND_REQUEST, "oi_esq acorda");
        uint8_t c = boot_with(r, net::G_OI, 90, 1);
        CHECK(c == Mimica::WAVE_REQUEST && r.sp.current() == M_WAVE, "acordou com oi_esq: aceno de boot com M_WAVE (lado guardado), mesmo com oi no boot");
        r.run_busy_expect(Mimica::WAVE_REQUEST, "WAVE busy");
        CHECK(r.cycle() == Mimica::LOWER_REQUEST, "baixa com LOWER");
        r.idle();
        CHECK(r.starts[M_WAVE_LF] == 0 && r.starts[M_WAVE] == 1, "nenhum M_WAVE_LF");
    }
    {   // costas: acordar com G_OI → M_WAVE (RF); com G_OI_ESQ → M_WAVE_LF
        Rig r(true, SL);
        r.send_n(net::G_OI, 3);
        uint8_t c = boot_with(r, net::G_OI, 90, 1);
        CHECK(c == Mimica::WAVE_REQUEST && r.sp.current() == M_WAVE, "costas: acordou com oi: aceno de boot com M_WAVE");
        r.run_busy_expect(Mimica::WAVE_REQUEST, "costas: WAVE busy");
        r.cycle(); r.idle();
        Rig q(true, SL);
        q.send_n(net::G_OI_ESQ, 3);
        c = boot_with(q, net::G_OI_ESQ, 90, 1);
        CHECK(c == Mimica::WAVE_L_REQUEST && q.sp.current() == M_WAVE_LF, "costas: acordou com oi_esq: aceno de boot com M_WAVE_LF");
        q.run_busy_expect(Mimica::WAVE_L_REQUEST, "costas: WAVE_LF busy");
        q.cycle(); q.idle();
    }
}

// ---------------------------------------------------------------------------------------------------------------
// (e) Dança: G_DANCA → M_DANCE → tchau (WAVE_L) → LOWER_L; só acordada; link perdido / corte da segurança sem tchau

static void dance_tests() {
    // --- acordada: danca ×3 → DANCE_REQUEST (0xF4 durante os 29 passos, pose AJS1 0), depois tchau (M_WAVE_LF) e LOWER_L; o gesto mantido não repete
    {
        Rig r; r.stand_up();
        CHECK(r.send(net::G_DANCA) == STOP && r.send(net::G_DANCA) == STOP, "danca: 2 pacotes ainda nada");
        CHECK(r.send(net::G_DANCA) == Mimica::DANCE_REQUEST, "danca ×3 → DANCE_REQUEST (0xF4)");
        CHECK(r.sp.busy() && r.sp.current() == M_DANCE && r.sp.step_count() == 29, "M_DANCE disparado (29 passos)");
        bool pose0 = true;
        for (int k = 0; r.sp.busy() && k < 800; ++k) {
            uint8_t c = r.cycle();
            if (r.sp.busy() && (c != Mimica::DANCE_REQUEST || r.m.pose() != Mimica::POSE_STAND)) pose0 = false;
        }
        CHECK(pose0, "durante a dança o código é sempre 0xF4 (nunca STOP) e a pose AJS1 segue 0");
        CHECK(r.sp.last_completed() == M_DANCE, "a dança completou");
        CHECK(r.cycle() == Mimica::WAVE_L_REQUEST && r.sp.current() == M_WAVE_LF, "termina com tchau: WAVE_L_REQUEST (M_WAVE_LF)");
        r.run_busy_expect(Mimica::WAVE_L_REQUEST, "tchau busy");
        CHECK(r.cycle() == Mimica::LOWER_L_REQUEST, "depois do tchau: LOWER_L_REQUEST");
        r.run_busy_expect(Mimica::LOWER_L_REQUEST, "LOWER_LF busy");
        r.send_n(net::G_DANCA, 40);
        r.idle();
        CHECK(r.norder == 4 && r.order[1] == M_DANCE && r.order[2] == M_WAVE_LF && r.order[3] == M_LOWER_LF && r.starts[M_DANCE] == 1,
              "ordem: STAND, DANCE, WAVE_LF, LOWER_LF; danca mantida não repete");
        // soltar e dançar de novo
        r.send_n(net::G_NEUTRO, 3, 0, 0);
        CHECK(r.send_n(net::G_DANCA, 3) == Mimica::DANCE_REQUEST && r.starts[M_DANCE] == 2, "danca de novo depois de soltar");
        r.run_busy_expect(Mimica::DANCE_REQUEST, "2ª dança busy");
        CHECK(r.cycle() == Mimica::WAVE_L_REQUEST && r.sp.current() == M_WAVE_LF && r.starts[M_WAVE_LF] == 2, "2ª dança: tchau (M_WAVE_LF)");
        r.run_busy_expect(Mimica::WAVE_L_REQUEST, "2º tchau busy");
        CHECK(r.cycle() == Mimica::LOWER_L_REQUEST, "e LOWER_L");
        r.run_busy_expect(Mimica::LOWER_L_REQUEST, "LOWER_LF busy");
        r.send_n(net::G_DANCA, 40);   // danca mantida: nem dança nem tchau de novo
        r.idle();
        CHECK(r.starts[M_DANCE] == 2 && r.starts[M_WAVE_LF] == 2, "danca mantida depois da 2ª: sem 3ª dança e sem tchau extra");
    }
    // --- --costas: o tchau continua com a pata ESQUERDA (WAVE_L_REQUEST)
    {
        Rig r(true); r.stand_up();
        CHECK(r.send_n(net::G_DANCA, 3) == Mimica::DANCE_REQUEST, "costas: danca");
        r.run_busy_expect(Mimica::DANCE_REQUEST, "costas: dança busy");
        CHECK(r.cycle() == Mimica::WAVE_L_REQUEST && r.sp.current() == M_WAVE_LF, "costas: tchau com M_WAVE_LF");
        r.idle();
    }
    // --- dormindo: danca é ignorada (não acorda)
    {
        Rig r(false, SL);
        bool woke = false;
        for (int i = 0; i < 20; ++i) if (r.send(net::G_DANCA) != STOP) woke = true;
        CHECK(!woke && r.m.state() == Mimica::DORMINDO && r.norder == 0 && r.sp.asleep() && servos_off(r), "dormindo: danca ignorada, nada dispara, servos soltos");
        // e depois de acordar com o oi, a danca funciona
        CHECK(r.send_n(net::G_OI_ESQ, 3) == Mimica::STAND_REQUEST, "oi acorda");
    }
    // --- danca pedida durante um aceno: espera o aceno e o LOWER, depois dança e acena o tchau
    {
        Rig r; r.stand_up();
        r.send_n(net::G_OI_ESQ, 3);
        for (int i = 0; i < 8; ++i) r.cycle();
        CHECK(r.send_n(net::G_DANCA, 3) == Mimica::WAVE_REQUEST && r.sp.current() == M_WAVE, "durante o aceno o código segue 0xF9");
        r.run_busy_expect(Mimica::WAVE_REQUEST, "WAVE busy");
        CHECK(r.cycle() == Mimica::LOWER_REQUEST, "primeiro LOWER");
        r.run_busy_expect(Mimica::LOWER_REQUEST, "LOWER busy");
        CHECK(r.cycle() == Mimica::DANCE_REQUEST && r.sp.current() == M_DANCE, "só depois a dança");
        r.run_busy_expect(Mimica::DANCE_REQUEST, "dança busy");
        r.cycle(); r.idle();   // tchau
        r.cycle(); r.idle();   // LOWER_L
        CHECK(r.norder >= 6 && r.order[r.norder - 5] == M_WAVE && r.order[r.norder - 4] == M_LOWER_RF && r.order[r.norder - 3] == M_DANCE &&
              r.order[r.norder - 2] == M_WAVE_LF && r.order[r.norder - 1] == M_LOWER_LF, "ordem: WAVE, LOWER_RF, DANCE, WAVE_LF (tchau), LOWER_LF");
    }
    // --- pata levantada: baixa antes de dançar
    {
        Rig r; r.stand_up();
        r.send_n(net::G_BRACO_DIR, 3); r.idle(); r.cycle();
        CHECK(r.m.pose() == Mimica::POSE_RAISED_L, "pré: pose L");
        r.send(net::G_DANCA); r.send(net::G_DANCA);
        CHECK(r.send(net::G_DANCA) == Mimica::LOWER_L_REQUEST, "pata no ar: LOWER_L primeiro");
        r.run_busy_expect(Mimica::LOWER_L_REQUEST, "LOWER busy");
        CHECK(r.cycle() == Mimica::DANCE_REQUEST, "e então a dança");
        r.idle();
    }
    // --- link perdido durante a dança: termina a dança, sem tchau
    {
        Rig r; r.stand_up();
        r.send_n(net::G_DANCA, 3);
        for (int i = 0; i < 10; ++i) r.cycle();
        r.linked = false;
        r.run_busy_expect(Mimica::DANCE_REQUEST, "dança busy com link perdido");
        CHECK(r.sp.last_completed() == M_DANCE, "a dança terminou apesar do link perdido");
        CHECK(r.cycle() == STOP && r.starts[M_WAVE_LF] == 0, "link perdido: sem tchau");
        r.idle();
        r.linked = true;
        for (int i = 0; i < 20; ++i) r.cycle();
        CHECK(r.starts[M_WAVE_LF] == 0 && r.starts[M_DANCE] == 1, "link volta com o pacote velho: nada");
    }
    // --- dança cortada pela segurança: sem tchau
    {
        Rig r; r.stand_up();
        r.send_n(net::G_DANCA, 3);
        for (int i = 0; i < 10; ++i) r.cycle();
        r.sp.stop_after_step();
        r.idle();
        CHECK(r.sp.last_completed() == M_STAND, "dança cortada não conta como concluída");
        CHECK(r.cycle() == STOP && r.starts[M_WAVE_LF] == 0, "dança cortada: sem tchau");
    }
}

// --demo dancar: depois de um abort no meio da dança + wake, só dança de novo depois de um M_STAND novo (senão o M_DANCE partiria da pose errada)
static void demo_dancar_tests() {
    Rig r;
    app::Demo d(app::Demo::DANCAR, 0, 30);
    auto step = [&]() -> uint8_t {
        Cmd c = d.next(r.sp);
        if (r.sp.aborted()) r.sp.wake();
        else if (c.action == app::Demo::STAND_REQUEST && r.sp.current() != M_STAND) r.started(M_STAND, 1);
        else if (c.action == app::Demo::DANCE_REQUEST && r.sp.current() != M_DANCE) r.started(M_DANCE, 1);
        r.regs.settle(); r.t += 20; r.sp.tick(r.t);
        return c.action;
    };
    int k = 0;
    while (!(r.sp.busy() && r.sp.current() == M_DANCE && r.sp.step_index() >= 5) && k++ < 4000) step();
    CHECK(r.sp.busy() && r.sp.current() == M_DANCE && r.norder == 2 && r.order[0] == M_STAND && r.order[1] == M_DANCE, "demo dancar: STAND e depois DANCE");
    r.sp.abort_now();
    uint8_t first = STOP;
    for (k = 0; (r.sp.aborted() || !r.sp.busy()) && k < 400; ++k) { uint8_t c = step(); if (!r.sp.aborted() && first == STOP && c != STOP) first = c; }
    CHECK(first == app::Demo::STAND_REQUEST && r.order[r.norder - 1] == M_STAND, "depois do abort + wake: levanta de novo (STAND_REQUEST), não dança direto");
    for (k = 0; !d.done(r.sp) && k < 6000; ++k) step();
    CHECK(d.done(r.sp) && r.norder == 4 && r.order[2] == M_STAND && r.order[3] == M_DANCE, "e só então dança: STAND, DANCE, (abort), STAND, DANCE");
}

int main() {
    link_tests();
    mimica_tests();
    costas_tests();
    standby_tests();
    oi_side_tests();
    dance_tests();
    demo_dancar_tests();
    if (fails) { std::printf("mimica: %d falhas\n", fails); return 1; }
    std::printf("mimica: 0 falhas\n");
    return 0;
}
