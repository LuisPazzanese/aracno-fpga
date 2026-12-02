// Conversão ângulo→HIGH_DUR igual ao CMotor da Terasic, divisor de velocidade,
// tempo de rampa do IP, tabelas de marcha e o avanço não bloqueante do Spider
// contra um banco de registradores simulado (modela o IP TERASIC_PWM_EX).
#include <cstdio>
#include <climits>
#include <cstring>
#include "hal/lwbridge.h"
#include "motor/pwm.h"
#include "motor/spider.h"
#include "fake_regs.h"

using namespace aracno;
using namespace aracno::motor;

static int fails = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FALHA linha %d: %s\n", __LINE__, msg); ++fails; } } while (0)

// Simulador de pés para as mímicas: joelho/tornozelo/quadril das 6 patas (índice perna*3 + junta). Uma pata está NO AR se joelho > tornozelo
// (MX que subiu: 60 > 45; X erguida: 60 > -45; no chão joelho == tornozelo, qualquer foot, inclusive a inclinação do lean).
// X = pata da frente que sobe, MX = do meio do mesmo lado, O = outra da frente, BO = de trás do outro lado (diagonal oposta).
// Devolve máscara de invariantes violados: 1 = pôr o joelho em 60 (subir; exceto foot 60 = tornozelo também a 60) parte de joelho < 60;
// 2 = só a MX sobe sem ser a X, com as outras 5 no chão; 4 = pousar no plano: uma pata que não é a X pousa com as outras 5 no chão e no mesmo foot,
// a X pousa em foot igual ao de O e MX; 8 = 2 patas no ar ao mesmo tempo; 16 = quadril só gira com o pé daquela pata fora do chão (antes e depois do passo);
// 32 = a X sobe sem o balanço feito (foot de BO > 45); 64 = velocidade do passo: só os passos que mexem APENAS na X, com ela no ar antes e depois,
// usam 80; qualquer outro (inclusive o de uma pata carregada) usa a do Spider (0).
static bool leg_air(const int* st, int leg) { return st[leg * 3 + 1] > st[leg * 3 + 2]; }
static unsigned physics(const Step* sq, int n, int x, int* st, unsigned ignore = 0) {
    const int ob = x == 0 ? 3 : 0, mx = x + 1, bo = ob + 2;
    unsigned bad = 0;
    for (int i = 0; i < n; ++i) {
        int before[18], after[18];
        for (int m = 0; m < 18; ++m) before[m] = after[m] = st[m];
        unsigned moved = 0;   // máscara das pernas cujo valor muda
        for (int j = 0; j < sq[i].n; ++j) {
            int mo = sq[i].a[j].motor;
            if (sq[i].a[j].deg != before[mo]) moved |= 1u << (mo / 3);
            after[mo] = sq[i].a[j].deg;
        }
        int nair = 0;
        for (int leg = 0; leg < 6; ++leg) {
            bool ab = leg_air(before, leg), aa = leg_air(after, leg);
            if (aa) ++nair;
            if (!ab && aa) {   // subiu
                if (leg == x) { if (before[bo * 3 + 1] <= 45) bad |= 32; }
                else {
                    if (leg != mx) bad |= 2;
                    for (int o = 0; o < 6; ++o) if (o != leg && leg_air(before, o)) bad |= 2;
                }
            }
            if (ab && !aa) {   // pousou
                int f = after[leg * 3 + 1];
                if (after[leg * 3 + 2] != f) bad |= 4;
                if (leg == x) { if (after[ob * 3 + 1] != f || after[mx * 3 + 1] != f) bad |= 4; }
                else
                    for (int o = 0; o < 6; ++o)
                        if (o != leg && (leg_air(after, o) || after[o * 3 + 1] != f || after[o * 3 + 2] != f)) bad |= 4;
            }
        }
        for (int j = 0; j < sq[i].n; ++j) {   // pôr um joelho em KNEE_UP (com o tornozelo fora de 60) parte de joelho < KNEE_UP
            int mo = sq[i].a[j].motor;
            if (mo % 3 == 1 && sq[i].a[j].deg == 60 && after[mo + 1] != 60 && before[mo] > 60) bad |= 1;
        }
        if (nair > 1) bad |= 8;
        for (int j = 0; j < sq[i].n; ++j) {
            int mo = sq[i].a[j].motor;
            if (mo % 3 == 0 && sq[i].a[j].deg != before[mo] && !(leg_air(before, mo / 3) && leg_air(after, mo / 3))) bad |= 16;
        }
        if (moved) {
            bool fast = moved == (1u << x) && leg_air(before, x) && leg_air(after, x);
            if (fast ? sq[i].speed != 80 : sq[i].speed != 0) bad |= 64;
        }
        for (int m = 0; m < 18; ++m) st[m] = after[m];
    }
    return bad & ~ignore;
}
// Confere um passo: nº de atribuições, pausa, velocidade e a lista (motor, graus) na ordem.
static bool step_eq(const Step& s, int pause, int speed, int n, const int (*a)[2]) {
    if (s.n != n || s.pause_ms != pause || s.speed != speed) return false;
    for (int j = 0; j < n; ++j) if (s.a[j].motor != a[j][0] || s.a[j].deg != a[j][1]) return false;
    return true;
}
static bool step_same(const Step& a, const Step& b) {
    if (a.n != b.n || a.pause_ms != b.pause_ms || a.speed != b.speed) return false;
    for (int j = 0; j < a.n; ++j) if (a.a[j].motor != b.a[j].motor || a.a[j].deg != b.a[j].deg) return false;
    return true;
}
static void stand_pose(int* deg) {
    static const int HIP0[6] = {-20, 0, 20, -20, 0, 20};
    for (int m = 0; m < 18; ++m) deg[m] = m % 3 == 0 ? HIP0[m / 3] : 45;
}
static bool is_stand_pose(const int* deg) {
    int ref[18];
    stand_pose(ref);
    for (int m = 0; m < 18; ++m) if (deg[m] != ref[m]) return false;
    return true;
}
// Estimativa do movimento: por passo, a maior rampa das juntas (ramp_ms do IP, com o divisor do passo) + a pausa; sem a granularidade do laço.
static uint32_t est_ms(const Step* sq, int n, int speed, int* deg) {
    uint32_t total = 0;
    for (int i = 0; i < n; ++i) {
        uint32_t mx = 0;
        uint32_t div = PwmBank::divider_for_speed(sq[i].speed ? sq[i].speed : speed);
        for (int j = 0; j < sq[i].n; ++j) {
            int m = sq[i].a[j].motor;
            uint32_t r = PwmBank::ramp_ms(PwmBank::angle_to_high_dur(static_cast<float>(deg[m]), m < 9),
                                          PwmBank::angle_to_high_dur(static_cast<float>(sq[i].a[j].deg), m < 9), div);
            if (r > mx) mx = r;
            deg[m] = sq[i].a[j].deg;
        }
        total += mx + sq[i].pause_ms;
    }
    return total;
}

int main() {
    // --- ângulo → HIGH_DUR (CMotor.cpp: 0,5 ms=25000 ↔ −90°, 1,5 ms=75000 ↔ 0°, 2,5 ms=125000 ↔ +90°)
    CHECK(PwmBank::angle_to_high_dur(-90.f, false) == 25000, "-90 → 25000");
    CHECK(PwmBank::angle_to_high_dur(0.f, false) == 75000, "0 → 75000");
    CHECK(PwmBank::angle_to_high_dur(90.f, false) == 125000, "+90 → 125000");
    CHECK(PwmBank::angle_to_high_dur(45.f, false) == 100000, "+45 → 100000");
    CHECK(PwmBank::angle_to_high_dur(45.f, true) == 50000, "espelhado +45 → 50000 (= -45)");
    CHECK(PwmBank::angle_to_high_dur(200.f, false) == 125000, "satura em +90");
    CHECK(PwmBank::angle_to_high_dur(-200.f, false) == 25000, "satura em -90");
    CHECK(PwmBank::angle_to_high_dur(-200.f, true) == 125000, "espelhado satura em +90");

    // --- divisor (CMotor::SetSpeed): speed 0 → 1150, 50 → 850, 100 → 550; >100 satura em 99 → 556
    CHECK(PwmBank::divider_for_speed(0) == 1150, "speed 0 → 1150");
    CHECK(PwmBank::divider_for_speed(50) == 850, "speed 50 → 850");
    CHECK(PwmBank::divider_for_speed(100) == 550, "speed 100 → 550");
    CHECK(PwmBank::divider_for_speed(101) == 556, "speed 101 satura como 99 → 556");
    CHECK(PwmBank::divider_for_speed(-5) == 1150, "speed negativo → 1150");

    // --- rampa: Δ ticks × (div+1) / 50 MHz. 45° = 25000 ticks; div 850 → 425,5 ms
    CHECK(PwmBank::ramp_ms(75000, 100000, 850) == 425, "45° a speed 50 ≈ 425 ms");
    CHECK(PwmBank::ramp_ms(100000, 75000, 850) == 425, "rampa simétrica");
    CHECK(PwmBank::ramp_ms(25000, 125000, 550) == 1102, "180° a div 550 ≈ 1,1 s");
    CHECK(PwmBank::ramp_ms(70000, 70000, 850) == 0, "sem movimento → 0");

    // --- base dos canais (hps_0.h): PWM0 em 0x110, PWM17 em 0x0
    CHECK(PwmBank::base_of(0) == 0x110 && PwmBank::base_of(17) == 0x0 && PwmBank::base_of(9) == 0x80, "bases");

    // --- init escreve TOTAL_DUR, divisor padrão 1700, ABORT 1 (soltos até o passo que os move); NÃO escreve HIGH_DUR (não arma);
    //     semeia o alvo conhecido lendo high_dur_temp (canal 5 "deixado" a +45° por outro processo).
    FakeRegs regs;
    regs.reg[5][1] = 100000; regs.temp[5] = 100000;
    PwmBank pwm;
    pwm.init(&regs);
    for (int i = 0; i < 18; ++i) {
        CHECK(regs.reg[i][0] == 1000000, "TOTAL_DUR = 1 000 000");
        CHECK(regs.reg[i][2] == 1700, "ADJ_SPEED padrão 1700");
        CHECK(regs.reg[i][3] == 1 && pwm.aborted(i), "init: ABORT 1 (servo solto)");
        if (i != 5) CHECK(regs.reg[i][1] == 0, "init não escreve HIGH_DUR");
    }
    CHECK(pwm.target_deg(5) == -45.0f, "semente: canal 5 (espelhado) lido como -45°");
    CHECK(pwm.target_deg(9) == 0.0f, "semente: canal nunca escrito = 0°");
    // ETA do primeiro movimento usa a semente: 45° de rampa a 1700 → ~850 ms
    pwm.move(5, 0.f, 0);
    CHECK(pwm.eta_ms(5) > 800 && pwm.eta_ms(5) < 1000, "ETA a partir da posição real");

    // --- move espelha motores 0–8 e não os 9–17
    pwm.move(0, 30.f, 1000);
    pwm.move(9, 30.f, 1000);
    CHECK(regs.reg[0][1] == PwmBank::angle_to_high_dur(30.f, true), "motor 0 espelhado");
    CHECK(regs.reg[9][1] == PwmBank::angle_to_high_dur(30.f, false), "motor 9 direto");
    CHECK(!pwm.ready(0), "não pronto antes de chegar");
    regs.settle();
    CHECK(pwm.ready(0) && pwm.ready(9), "pronto após chegar");
    pwm.abort_all(true);
    for (int i = 0; i < 18; ++i) CHECK(regs.reg[i][3] == 1, "ABORT em todos");
    pwm.abort_all(false);

    // --- tabelas de marcha
    Step seq[Spider::MAX_STEPS];
    int n = Spider::build(M_FORWARD, seq);
    CHECK(n == 6, "MoveForward tem 6 passos");
    CHECK(seq[0].n == 3 && seq[1].n == 6 && seq[2].n == 3, "passos 1-3 do ciclo: 3, 6, 3 motores");
    // passo 1: tripé 1 (RF, LM, RB) joelhos a 60
    CHECK(seq[0].a[0].motor == 1 && seq[0].a[0].deg == 60, "RF joelho 60");
    CHECK(seq[0].a[1].motor == 13 && seq[0].a[1].deg == 60, "LM joelho 60");
    CHECK(seq[0].a[2].motor == 7 && seq[0].a[2].deg == 60, "RB joelho 60");
    // passo 2: quadris tripé 1 = base+20 (RF -20+20=0, LM 0+20=20, RB 20+20=40); tripé 2 = base-20
    CHECK(seq[1].a[0].motor == 0 && seq[1].a[0].deg == 0, "RF quadril 0");
    CHECK(seq[1].a[3].motor == 9 && seq[1].a[3].deg == -40, "LF quadril -40");
    int nb = Spider::build(M_BACKWARD, seq);
    CHECK(nb == 6 && seq[1].a[0].deg == -40 && seq[1].a[3].deg == 0, "backward inverte quadris");
    // M_STAND = fold_pose (18) + Standup sem o passo dos quadris (10) + Reset (6) + teste das patas (12) = 46 passos.
    int ns = Spider::build(M_STAND, seq);
    CHECK(ns == 18 + 10 + 6 + 12, "STAND: 18 dobrar + 10 joelhos + 6 reset + 12 teste das patas");
    CHECK(ns <= Spider::MAX_STEPS, "STAND cabe em MAX_STEPS");
    {
        static const int hipb[6] = {-20, 0, 20, -20, 0, 20};
        // passos 1-18: uma junta por passo, pausa 100 ms, junta-major (quadris, joelhos, tornozelos), alvos (hip0, 90, 45)
        bool fold_ok = ns == 46;
        for (int i = 0; fold_ok && i < 18; ++i) {
            int joint = i / 6, leg = i % 6;
            int want = joint == 0 ? hipb[leg] : joint == 1 ? 90 : 45;
            if (seq[i].n != 1 || seq[i].pause_ms != 100 || seq[i].a[0].motor != leg * 3 + joint || seq[i].a[0].deg != want) fold_ok = false;
        }
        CHECK(fold_ok, "STAND 1-18: uma junta por passo, 100 ms, junta-major, alvos (hip0, 90, 45)");
        // passos 19-28: joelhos 90→45 de 5 em 5 com tornozelo 45 nas 6 patas (12 atribuições), sem pausa
        bool knee_ok = ns == 46;
        for (int i = 0; knee_ok && i < 10; ++i) {
            const Step& st = seq[18 + i];
            int k = 90 - 5 * i;
            if (st.n != 12 || st.pause_ms != 0) { knee_ok = false; break; }
            int nk = 0, na = 0;
            for (int j = 0; j < st.n; ++j) {
                int joint = st.a[j].motor % 3;
                if (joint == 1 && st.a[j].deg == k) ++nk;
                else if (joint == 2 && st.a[j].deg == 45) ++na;
                else knee_ok = false;
            }
            if (nk != 6 || na != 6) knee_ok = false;
        }
        CHECK(knee_ok, "STAND 19-28: joelhos 90→45 em passos de 5° com tornozelo 45, 6 patas");
        // passos 29-34: reset_pose (mesmos 6 passos do M_SLEEP_POSE)
        Step rs[Spider::MAX_STEPS];
        int nrs = Spider::build(M_SLEEP_POSE, rs);
        bool reset_ok = ns == 46 && nrs == 6;
        for (int i = 0; reset_ok && i < 6; ++i) {
            const Step& a = seq[28 + i];
            if (a.n != rs[i].n || a.pause_ms != rs[i].pause_ms) { reset_ok = false; break; }
            for (int j = 0; j < a.n; ++j)
                if (a.a[j].motor != rs[i].a[j].motor || a.a[j].deg != rs[i].a[j].deg) reset_ok = false;
        }
        CHECK(reset_ok, "STAND 29-34: reset_pose (= M_SLEEP_POSE)");
        // passos 35-46: teste das patas RF, RM, RB, LF, LM, LB: joelho 60 e depois 45, uma pata por passo
        bool check_ok = ns == 46;
        for (int leg = 0; check_ok && leg < 6; ++leg) {
            const Step& up = seq[34 + 2 * leg];
            const Step& dn = seq[35 + 2 * leg];
            if (up.n != 1 || up.pause_ms != 0 || up.a[0].motor != leg * 3 + 1 || up.a[0].deg != 60) check_ok = false;
            if (dn.n != 1 || dn.pause_ms != 0 || dn.a[0].motor != leg * 3 + 1 || dn.a[0].deg != 45) check_ok = false;
        }
        CHECK(check_ok, "STAND 35-46: teste de cada pata (RF,RM,RB,LF,LM,LB): joelho 60 e depois 45");
    }
    // Bug visto no lab: o Init a 0° deixava as patas na horizontal e a aranha caía da mesa. Nenhum passo de M_STAND/M_LIE leva
    // joelho ou tornozelo a 0°, nem quadril, exceto o quadril das pernas do meio (hip0 = 0).
    {
        static const Motion ms[2] = {M_STAND, M_LIE};
        for (int mi = 0; mi < 2; ++mi) {
            Step zz[Spider::MAX_STEPS];
            int nzz = Spider::build(ms[mi], zz);
            bool no_zero = nzz > 0;
            for (int i = 0; i < nzz; ++i)
                for (int j = 0; j < zz[i].n; ++j) {
                    int motor = zz[i].a[j].motor, leg = motor / 3, joint = motor % 3;
                    bool middle_hip = joint == 0 && (leg == 1 || leg == 4);
                    if (zz[i].a[j].deg == 0 && !middle_hip) no_zero = false;
                }
            CHECK(no_zero, "STAND/LIE: nenhuma junta vai a 0° (patas na horizontal), exceto o quadril do meio");
        }
    }
    // M_ZERO = CSpider::Init sozinho: 18 passos, 1 junta em 0° cada, pausa 100 ms, ordem junta-major.
    Step zs[Spider::MAX_STEPS];
    int nz = Spider::build(M_ZERO, zs);
    CHECK(nz == 18, "ZERO: 18 passos");
    bool zero_ok = true;
    for (int i = 0; i < nz; ++i) {
        int joint = i / 6, leg = i % 6;
        if (zs[i].n != 1 || zs[i].pause_ms != 100 || zs[i].a[0].deg != 0 || zs[i].a[0].motor != leg * 3 + joint) zero_ok = false;
    }
    CHECK(zero_ok, "ZERO: uma junta em 0° por passo, 100 ms, junta 0 das pernas 0..5, depois 1, depois 2");
    // M_LIE = fold_pose: 18 passos, uma junta por passo, 100 ms, junta-major, alvos (hip0, 90, 45); nunca ergue (sem passo a 45 no joelho).
    {
        static const int hipb[6] = {-20, 0, 20, -20, 0, 20};
        Step ls[Spider::MAX_STEPS];
        int nlie = Spider::build(M_LIE, ls);
        CHECK(nlie == 18, "LIE: 18 passos (fold_pose)");
        bool lie_ok = nlie == 18;
        for (int i = 0; lie_ok && i < 18; ++i) {
            int joint = i / 6, leg = i % 6;
            int want = joint == 0 ? hipb[leg] : joint == 1 ? 90 : 45;
            if (ls[i].n != 1 || ls[i].pause_ms != 100 || ls[i].a[0].motor != leg * 3 + joint || ls[i].a[0].deg != want) lie_ok = false;
        }
        CHECK(lie_ok, "LIE: uma junta por passo, 100 ms, junta-major, alvos (hip0, 90, 45)");
        // os 18 primeiros passos do STAND são os mesmos do LIE
        bool pre_ok = nlie == 18 && ns >= 18;
        for (int i = 0; pre_ok && i < 18; ++i) {
            if (seq[i].n != ls[i].n || seq[i].pause_ms != ls[i].pause_ms) { pre_ok = false; break; }
            for (int j = 0; j < seq[i].n; ++j)
                if (seq[i].a[j].motor != ls[i].a[j].motor || seq[i].a[j].deg != ls[i].a[j].deg) pre_ok = false;
        }
        CHECK(pre_ok, "LIE e STAND compartilham os 18 primeiros passos (fold_pose)");
    }
    // Armamento no escuro + liberação servo a servo: init deixa ABORT=1; arm_dark só escreve HIGH_DUR=75000 depois de ABORT=1 e
    // ≥ 40 ms (o ABORT só vale no fim do período de 20 ms) e nunca escreve ABORT=0; o M_STAND religa exatamente o servo de cada passo.
    {
        FakeRegs dr;
        dr.logging = true; dr.auto_settle = true;
        PwmBank dp;
        dp.init(&dr);
        float lie[PwmBank::N];
        Spider::lie_pose(lie);
        CHECK(lie[0] == -20.f && lie[1] == 90.f && lie[2] == 45.f && lie[3] == 0.f && lie[6] == 20.f && lie[17] == 45.f, "lie_pose: hip0/90/45");
        CHECK(dp.arm_dark(lie), "arm_dark conclui (STATUS de todos)");
        bool abort0 = false;
        for (int i = 0; i < dr.nlog; ++i) if (dr.log[i].idx == 3 && dr.log[i].v == 0) abort0 = true;
        CHECK(!abort0, "arm_dark nunca escreve ABORT=0");
        bool order_ok = true;
        for (int c = 0; c < 18; ++c) {
            int ia = -1, ih = -1;   // última escrita ABORT=1 antes da 1ª HIGH_DUR=75000 do canal
            for (int i = 0; i < dr.nlog; ++i) {
                if (dr.log[i].ch != c) continue;
                if (dr.log[i].idx == 1 && dr.log[i].v == 75000 && ih < 0) ih = i;
                if (dr.log[i].idx == 3 && dr.log[i].v == 1 && ih < 0) ia = i;
            }
            if (ia < 0 || ih < 0 || dr.log[ih].us - dr.log[ia].us < 40000) order_ok = false;
        }
        CHECK(order_ok, "arm_dark: HIGH_DUR=75000 só depois de ABORT=1 no canal e >= 40 ms depois");
        bool at_pose = true, still_off = true;
        for (int c = 0; c < 18; ++c) {
            if (dr.reg[c][1] != PwmBank::angle_to_high_dur(lie[c], c < 9)) at_pose = false;
            if (dr.reg[c][3] != 1 || !dp.aborted(c)) still_off = false;
            if (dr.reg[c][2] != PwmBank::DIV_DEFAULT) at_pose = false;   // divisor restaurado
        }
        CHECK(at_pose, "arm_dark: todos em HIGH_DUR da pose deitada e divisor restaurado");
        CHECK(still_off, "arm_dark: servos continuam soltos (ABORT=1)");

        // arm_dark só retorna depois de TODOS os canais prontos (STATUS): o alvo chega na 40ª leitura de STATUS.
        {
            FakeRegs lr;
            lr.settle_after_reads = 40;
            PwmBank lp;
            lp.init(&lr);
            bool lok = lp.arm_dark(lie);
            bool all_ready = true;
            for (int c = 0; c < 18; ++c) if (!lp.ready(c)) all_ready = false;
            CHECK(lok && lr.status_reads >= 40 && all_ready, "arm_dark espera o STATUS de todos (>= 40 leituras) antes de retornar true");
            // nunca fica pronto: false dentro do timeout curto, sem travar
            FakeRegs nr;
            nr.settle_after_reads = INT_MAX;
            PwmBank np;
            np.init(&nr);
            uint64_t u0 = aracno::hal::now_us();
            bool nok = np.arm_dark(lie, 60);
            uint64_t el = aracno::hal::now_us() - u0;
            CHECK(!nok, "arm_dark devolve false se o STATUS nunca chega");
            CHECK(el >= 60000 + 40000 && el < 1000000, "arm_dark respeita o timeout (60 ms + 40 ms de ABORT) sem travar");
            bool div_back = true;
            for (int c = 0; c < 18; ++c) if (nr.reg[c][2] != PwmBank::DIV_DEFAULT) div_back = false;
            CHECK(div_back, "arm_dark restaura o divisor mesmo no timeout");
        }
        // M_STAND: o passo k (k < 18) religa exatamente o motor do passo e mais nenhum; no fim, todos religados.
        Spider sk;
        sk.attach(&dp);
        uint32_t tt = 50000;
        CHECK(sk.start(M_STAND, 1, tt), "start STAND após arm_dark");
        bool rel_ok = true;
        int prev = -1, guard2 = 0;
        for (;;) {
            int k = sk.step_index();
            if (k != prev) {
                prev = k;
                if (k < 18) {
                    int want = (k % 6) * 3 + k / 6, nrel = 0;
                    for (int c = 0; c < 18; ++c) {
                        if (dr.reg[c][3] == 0) ++nrel;
                        if ((dr.reg[c][3] == 0) != (c == want || (c % 3 * 6 + c / 3) < k)) rel_ok = false;   // liberados = passos 0..k
                    }
                    if (nrel != k + 1) rel_ok = false;
                }
            }
            if (!sk.busy() || guard2++ > 2000) break;
            tt += 20; sk.tick(tt);
        }
        CHECK(rel_ok, "STAND: o passo k religa exatamente o motor do passo (um por vez, junta-major)");
        bool all_on = true;
        for (int c = 0; c < 18; ++c) if (dr.reg[c][3] != 0 || dp.aborted(c)) all_on = false;
        CHECK(all_on && !sk.busy() && sk.last_completed() == M_STAND, "depois do STAND todos religados");
        // ordem das liberações no log = ordem dos 18 passos
        int n0 = 0, expect_ord = 0;
        bool ord_ok = true;
        for (int i = 0; i < dr.nlog; ++i)
            if (dr.log[i].idx == 3 && dr.log[i].v == 0) {
                if (dr.log[i].ch != (expect_ord % 6) * 3 + expect_ord / 6) ord_ok = false;
                ++expect_ord; ++n0;
            }
        CHECK(ord_ok && n0 == 18, "ABORT=0 escrito 18 vezes, na ordem junta-major dos passos");
        // abort_now solta todos de novo (o wake religa, testado adiante)
        sk.start(M_STAND, 1, tt);
        sk.abort_now();
        for (int c = 0; c < 18; ++c) CHECK(dr.reg[c][3] == 1 && dp.aborted(c), "abort_now solta todos");
    }
    // --- Mímica rápida: prep (só a MX), "balanço" (lean, 6 patas no chão), erguer, 3 balanços do quadril e descida em 6 passos. Motor = perna*3 + junta (RF=0 … LB=5; hip=0, knee=1, ankle=2).
    {
        static const int HIP0[6] = {-20, 0, 20, -20, 0, 20};
        static const int LEAN_D[4] = {0, 8, 12, 16};   // apoio 1..3
        const int xs[2] = {0, 3};                      // RF, LF
        Step st[Spider::MAX_STEPS], wv[Spider::MAX_STEPS], lw[Spider::MAX_STEPS], tmp[Spider::MAX_STEPS];
        unsigned bad_all = 0;

        for (int xi = 0; xi < 2; ++xi) {
            const int x = xs[xi], ob = x == 0 ? 3 : 0;
            const int mx = x + 1, bx = x + 2, o = ob, mo = ob + 1, bo = ob + 2;
            Motion raise = x == 0 ? M_RAISE_RF : M_RAISE_LF;
            Motion wave = x == 0 ? M_WAVE : M_WAVE_LF;
            Motion lower = x == 0 ? M_LOWER_RF : M_LOWER_LF;
            for (int lvl = 1; lvl <= 3; ++lvl) {
                const int d = LEAN_D[lvl];
                int nr = Spider::build(raise, st, lvl);
                CHECK(nr == 6, "RAISE: prep (3) + lean (1) + erguer (2) = 6 passos");
                const int r0[][2] = {{mx * 3 + 1, 60}};
                const int r1[][2] = {{mx * 3, -20}};
                const int r2[][2] = {{mx * 3 + 2, 45}, {mx * 3 + 1, 45}};
                const int r3[][2] = {{o * 3 + 2, 55}, {o * 3 + 1, 55}, {mx * 3 + 2, 55}, {mx * 3 + 1, 55}, {x * 3 + 2, 55}, {x * 3 + 1, 55},
                                     {mo * 3 + 2, 55 + d / 2}, {mo * 3 + 1, 55 + d / 2}, {bx * 3 + 2, 55 + d / 2}, {bx * 3 + 1, 55 + d / 2},
                                     {bo * 3 + 2, 55 + d}, {bo * 3 + 1, 55 + d}};
                const int r4[][2] = {{x * 3 + 1, 60}};
                const int r5[][2] = {{x * 3 + 2, -45}};
                CHECK(nr == 6 && step_eq(st[0], 80, 0, 1, r0) && step_eq(st[1], 0, 0, 1, r1) && step_eq(st[2], 80, 0, 2, r2),
                      "prep(X): só a MX: joelho 60 (80 ms); quadril HIP_F (-20, 0 ms); tornozelo 45 + joelho 45 (80 ms); velocidade do Spider");
                CHECK(nr == 6 && step_eq(st[3], 100, 0, 12, r3),
                      "lean: 1 passo (100 ms) nas 6 patas: foot de O, MX e X = 55, de MO e BX = 55+d/2, de BO = 55+d; velocidade do Spider");
                CHECK(nr == 6 && step_eq(st[4], 100, 0, 1, r4) && step_eq(st[5], 100, 80, 1, r5),
                      "raise: joelho de X a 60 (100 ms) e tornozelo a -45 (100 ms, velocidade de passo 80)");
                bool no_hip = nr == 6;
                for (int j = 0; no_hip && j < st[3].n; ++j) if (st[3].a[j].motor % 3 == 0) no_hip = false;
                CHECK(no_hip, "lean: nenhum quadril");

                // WAVE = RAISE + 3 balanços do quadril de X: HIP_F+20 (0°) e HIP_F-20 (-40°), passos rápidos
                int nw = Spider::build(wave, wv, lvl);
                CHECK(nw == 12, "WAVE: 6 (como RAISE) + 6 balanços = 12 passos");
                bool same = nw == 12;
                for (int i = 0; same && i < 6; ++i) if (!step_same(wv[i], st[i])) same = false;
                CHECK(same, "WAVE: os 6 primeiros passos = RAISE");
                bool sw = nw == 12;
                for (int k = 0; sw && k < 6; ++k) {
                    const int hs[][2] = {{x * 3, k % 2 == 0 ? 0 : -40}};
                    if (!step_eq(wv[6 + k], 0, 80, 1, hs)) sw = false;
                }
                CHECK(sw, "WAVE: 3 balanços do quadril de X, 0° e -40° (HIP_F±20), um por passo, begin(0), velocidade de passo 80");

                // LOWER (6 passos): X no ar volta (quadril base + tornozelo 45, rápido); X pousa em 45; unlean; MX volta
                int nl = Spider::build(lower, lw, lvl);
                CHECK(nl == 6, "LOWER: 6 passos");
                const int l0[][2] = {{x * 3, HIP0[x]}, {x * 3 + 2, 45}};
                const int l1[][2] = {{x * 3 + 2, 55}, {x * 3 + 1, 55}};
                const int l2[][2] = {{x * 3 + 2, 45}, {x * 3 + 1, 45}, {o * 3 + 2, 45}, {o * 3 + 1, 45}, {mx * 3 + 2, 45}, {mx * 3 + 1, 45},
                                     {mo * 3 + 2, 45}, {mo * 3 + 1, 45}, {bx * 3 + 2, 45}, {bx * 3 + 1, 45}, {bo * 3 + 2, 45}, {bo * 3 + 1, 45}};
                const int l3[][2] = {{mx * 3 + 1, 60}};
                const int l4[][2] = {{mx * 3, HIP0[mx]}};
                const int l5[][2] = {{mx * 3 + 2, 45}, {mx * 3 + 1, 45}};
                CHECK(nl == 6 && step_eq(lw[0], 100, 80, 2, l0) && step_eq(lw[1], 100, 0, 2, l1) && step_eq(lw[2], 100, 0, 12, l2),
                      "LOWER: X (quadril base + tornozelo 45, 100 ms, vel. 80); X pousa em 55 (altura de O e MX, 100 ms); unlean das 6 patas a 45 (100 ms)");
                CHECK(nl == 6 && step_eq(lw[3], 80, 0, 1, l3) && step_eq(lw[4], 0, 0, 1, l4) && step_eq(lw[5], 80, 0, 2, l5),
                      "LOWER: a MX volta: joelho 60 (80 ms), quadril HIP_M (0 ms), pousa em 45 (80 ms)");

                // pose final e invariantes físicos (RAISE/WAVE seguido de LOWER): as 18 juntas voltam a (hip0, 45, 45)
                for (int pass = 0; pass < 2; ++pass) {
                    int deg[18];
                    stand_pose(deg);
                    int n1 = Spider::build(pass ? wave : raise, tmp, lvl);
                    bad_all |= physics(tmp, n1, x, deg);
                    CHECK(leg_air(deg, x) && deg[x * 3 + 1] == 60 && deg[x * 3 + 2] == -45, "RAISE/WAVE termina com a X no ar (joelho 60, tornozelo -45)");
                    int n2 = Spider::build(lower, tmp, lvl);
                    bad_all |= physics(tmp, n2, x, deg);
                    CHECK(is_stand_pose(deg), "RAISE/WAVE seguido de LOWER devolve as 18 juntas à pose em pé");
                }
                // cortes: RAISE/WAVE cortado em qualquer passo k e depois o LOWER inteiro (o cérebro baixa uma pata possivelmente no ar)
                for (int pass = 0; pass < 2; ++pass) {
                    int nfull = Spider::build(pass ? wave : raise, tmp, lvl);
                    for (int k = 0; k <= nfull; ++k) {
                        int deg[18];
                        stand_pose(deg);
                        Spider::build(pass ? wave : raise, tmp, lvl);
                        bad_all |= physics(tmp, k, x, deg);
                        int n2 = Spider::build(lower, tmp, lvl);
                        // Corte logo depois do lean (k = 4): a X está em 55/55 e o passo 0 do LOWER leva o tornozelo dela a 45: ela sobe 10° a velocidade de
                        // passo, com o corpo baixo e as outras 5 apoiando (mesmo caso do corte do LOWER no passo 2, abaixo).
                        if (k == 4) { bad_all |= physics(tmp, 1, x, deg, 64); bad_all |= physics(tmp + 1, n2 - 1, x, deg); }
                        else bad_all |= physics(tmp, n2, x, deg);
                        CHECK(is_stand_pose(deg), "corte do RAISE/WAVE no passo k + LOWER inteiro devolve a pose em pé");
                    }
                }
                // LOWER cortado em qualquer passo k e repetido inteiro (idempotente): termina em pé
                for (int k = 0; k <= 6; ++k) {
                    int deg[18];
                    stand_pose(deg);
                    Spider::build(raise, tmp, lvl);
                    bad_all |= physics(tmp, 6, x, deg);
                    Spider::build(lower, tmp, lvl);
                    bad_all |= physics(tmp, k, x, deg);
                    int n3 = Spider::build(lower, tmp, lvl);
                    // Corte depois de a X pousar em 55 (k = 2): o passo 0 repetido leva o tornozelo da X de 55 a 45 e ela sobe 10° por um passo (a 80,
                    // com o corpo ainda baixo e inclinado e as outras 5 apoiando); é o único caso em que a X sai do chão a velocidade de passo.
                    if (k == 2) { bad_all |= physics(tmp, 1, x, deg, 64); bad_all |= physics(tmp + 1, n3 - 1, x, deg); }
                    else bad_all |= physics(tmp, n3, x, deg);
                    CHECK(is_stand_pose(deg), "LOWER cortado no passo k e repetido termina em pé");
                }
            }
            // os níveis diferem: só o passo do lean muda (mesmos passos, ângulos de BO, MO, BX)
            Step a1[Spider::MAX_STEPS], a3[Spider::MAX_STEPS];
            int n1 = Spider::build(raise, a1, 1), n3 = Spider::build(raise, a3, 3);
            bool diff = n1 == n3;
            bool others_same = diff;
            for (int i = 0; i < n1; ++i) if (i != 3 && !step_same(a1[i], a3[i])) others_same = false;
            CHECK(diff && others_same && !step_same(a1[3], a3[3]), "nível 3 inclina mais que o nível 1: só o passo do lean (passo 3) difere");
        }
        CHECK(!(bad_all & 1), "físico: toda subida de pata parte de joelho < KNEE_UP (não estende a perna ao 'levantar')");
        CHECK(!(bad_all & 2), "físico: só a MX sobe antes da X, com as outras 5 no chão");
        CHECK(!(bad_all & 4), "físico: nenhuma pata pousa fora do plano das demais (X: igual a O e MX)");
        CHECK(!(bad_all & 8), "físico: nunca 2 patas no ar ao mesmo tempo");
        CHECK(!(bad_all & 16), "físico: o quadril só gira com o pé daquela pata fora do chão (nenhum no lean/unlean)");
        CHECK(!(bad_all & 32), "físico: a X só sobe depois do balanço (lean)");
        CHECK(!(bad_all & 64), "físico: só os passos que mexem apenas na X já no ar têm velocidade 80; pata carregada nunca");
        // o padrão (sem argumento) é o nível 2 (lean 12°: BO foot 57)
        Step d2[Spider::MAX_STEPS], e2[Spider::MAX_STEPS];
        Spider::build(M_RAISE_RF, d2);
        Spider::build(M_RAISE_RF, e2, 2);
        CHECK(d2[3].a[10].deg == 67 && d2[3].a[11].deg == 67 && step_same(d2[3], e2[3]), "padrão = nível 2 (foot de BO 55+12 = 67)");
        // Spider::set_apoio satura em 1..3 e é o nível que o start() usa
        {
            FakeRegs ar;
            ar.auto_settle = true;
            PwmBank ap;
            ap.init(&ar);
            Spider sa;
            sa.attach(&ap);
            CHECK(sa.apoio() == 2, "apoio padrão 2");
            sa.set_apoio(9); CHECK(sa.apoio() == 3, "set_apoio satura em 3");
            sa.set_apoio(0); CHECK(sa.apoio() == 1, "set_apoio satura em 1");
            sa.set_apoio(3);
            uint32_t ta = 1000;
            CHECK(sa.start(M_RAISE_RF, 1, ta), "start RAISE_RF");
            int g = 0;
            while (sa.step_index() < 4 && g++ < 2000) { ta += 20; sa.tick(ta); }
            CHECK(ar.reg[17][1] == PwmBank::angle_to_high_dur(71.f, false) && ar.reg[16][1] == PwmBank::angle_to_high_dur(71.f, false),
                  "start() usa o nível do set_apoio (nível 3: pé da LB (BO) a 55+16 = 71)");
        }
        // tempos estimados (soma da maior rampa de cada passo + pausas) a --speed 30, apoio 2: janelas largas que pegam uma regressão grosseira
        {
            int deg[18];
            Step es[Spider::MAX_STEPS];
            stand_pose(deg);
            int ne = Spider::build(M_RAISE_RF, es, 2);
            uint32_t t_raise = est_ms(es, ne, 30, deg);
            ne = Spider::build(M_WAVE, es, 2);
            stand_pose(deg);
            uint32_t t_wave = est_ms(es, ne, 30, deg);
            ne = Spider::build(M_LOWER_RF, es, 2);
            uint32_t t_lower = est_ms(es, ne, 30, deg);   // a partir do fim do WAVE
            CHECK(t_raise >= 1500 && t_raise <= 2300, "RAISE a speed 30: ~2 s");
            CHECK(t_wave >= 3000 && t_wave <= 4000, "WAVE a speed 30: ~3,5 s");
            CHECK(t_lower >= 1500 && t_lower <= 2300, "LOWER a speed 30: ~2 s");
        }
        // M_SLEEP_POSE (Reset da Terasic) inalterado: (RF,LB), (RM,LM), (RB,LF); joelho 60 + quadril base + tornozelo 45; depois joelho 45
        Step sl[Spider::MAX_STEPS];
        int nsl = Spider::build(M_SLEEP_POSE, sl);
        static const int pairs[3][2] = {{0, 5}, {1, 4}, {2, 3}};
        bool rst = nsl == 6;
        for (int k = 0; rst && k < 3; ++k) {
            int i = pairs[k][0], j = pairs[k][1];
            const Step& a = sl[2 * k];
            const Step& b2 = sl[2 * k + 1];
            const int exp[6][2] = {{i * 3 + 1, 60}, {j * 3 + 1, 60}, {i * 3, HIP0[i]}, {j * 3, HIP0[j]}, {i * 3 + 2, 45}, {j * 3 + 2, 45}};
            if (a.n != 6 || a.pause_ms != 0) rst = false;
            for (int q = 0; rst && q < 6; ++q) if (a.a[q].motor != exp[q][0] || a.a[q].deg != exp[q][1]) rst = false;
            if (b2.n != 2 || b2.pause_ms != 0 || b2.a[0].motor != i * 3 + 1 || b2.a[0].deg != 45 || b2.a[1].motor != j * 3 + 1 || b2.a[1].deg != 45) rst = false;
        }
        CHECK(rst, "M_SLEEP_POSE = Reset da Terasic, inalterado (6 passos, pares (RF,LB), (RM,LM), (RB,LF))");
    }
    // --- M_LIE_DOWN: de pé → deitada, o inverso do Standup (joelhos 50..90 de 5 em 5, tornozelo 45, 6 patas por passo, sem pausa nem velocidade própria)
    {
        Step ld[Spider::MAX_STEPS], stn[Spider::MAX_STEPS];
        int nld = Spider::build(M_LIE_DOWN, ld);
        int nst = Spider::build(M_STAND, stn);
        CHECK(nld == 9 && nst == 46, "LIE_DOWN: 9 passos (joelhos 50..90)");
        bool ok = nld == 9 && nst == 46;
        for (int j = 0; ok && j < 9; ++j) {
            const Step& q = ld[j];
            int k = 50 + 5 * j;
            if (q.n != 12 || q.pause_ms != 0 || q.speed != 0) { ok = false; break; }
            for (int a = 0; a < 12; ++a)
                if (q.a[a].motor != (a / 2) * 3 + (a % 2 == 0 ? 1 : 2) || q.a[a].deg != (a % 2 == 0 ? k : 45)) ok = false;
            if (!step_same(q, stn[18 + 8 - j])) ok = false;   // = o passo do Standup (joelhos 90→45) ao contrário
        }
        CHECK(ok, "LIE_DOWN: joelhos 50..90 de 5 em 5 com tornozelo 45 nas 6 patas; cada passo = um passo do Standup ao contrário");
        int deg[18];
        stand_pose(deg);
        for (int j = 0; j < nld; ++j) for (int a = 0; a < ld[j].n; ++a) deg[ld[j].a[a].motor] = ld[j].a[a].deg;
        float lie[PwmBank::N];
        Spider::lie_pose(lie);
        bool at_lie = true;
        for (int m = 0; m < 18; ++m) if (static_cast<float>(deg[m]) != lie[m]) at_lie = false;
        CHECK(at_lie, "LIE_DOWN a partir da pose em pé termina na pose deitada (lie_pose = M_LIE)");
        int ne = nld;
        stand_pose(deg);
        uint32_t t_lie = est_ms(ld, ne, 30, deg);
        CHECK(t_lie <= 1200, "LIE_DOWN a speed 30: cerca de 1 s");
    }
    // --- M_DANCE: 29 passos a partir da pose em pé: stomps (1 pata por vez), "sim", "não", pulo, rebolado; fora dos stomps as 6 patas ficam no chão
    {
        static const int HIP0[6] = {-20, 0, 20, -20, 0, 20};
        Step dn[Spider::MAX_STEPS], tt1[Spider::MAX_STEPS];
        int nd = Spider::build(M_DANCE, dn);
        CHECK(nd == 8 + 4 + 8 + 4 + 5 && nd <= Spider::MAX_STEPS, "DANCE: 8 stomps + 4 sim + 8 não + 4 pulo + 5 rebolado = 29 passos");
        bool st_ok = nd == 29;
        static const int stomp_motor[4] = {1, 1, 10, 10}, stomp_deg[4] = {60, 45, 60, 45};   // joelho da RF (motor 1) e da LF (motor 10)
        for (int i = 0; st_ok && i < 8; ++i) {
            const int a[][2] = {{stomp_motor[i % 4], stomp_deg[i % 4]}};
            if (!step_eq(dn[i], 60, 0, 1, a)) st_ok = false;
        }
        CHECK(st_ok, "DANCE 0-7: stomp: joelho da RF 60→45, da LF 60→45, ×2; uma pata por passo, 60 ms");
        static const Motion tl[] = {M_TILT_F, M_TILT_N, M_TILT_B, M_TILT_N, M_TILT_R, M_TILT_N, M_TILT_L, M_TILT_N, M_TILT_R, M_TILT_N, M_TILT_L, M_TILT_N};
        bool tilt_ok = nd == 29;
        for (int i = 0; tilt_ok && i < 12; ++i) {
            Spider::build(tl[i], tt1);   // 1 passo
            const Step& q = dn[8 + i];
            int pause = i < 4 ? 150 : 120;
            if (q.n != tt1[0].n || q.pause_ms != pause || q.speed != 0) { tilt_ok = false; break; }
            for (int j = 0; j < q.n; ++j) if (q.a[j].motor != tt1[0].a[j].motor || q.a[j].deg != tt1[0].a[j].deg) tilt_ok = false;
        }
        CHECK(tilt_ok, "DANCE 8-19: 'sim' (TILT_F,N,B,N, 150 ms) e 'não' (TILT_R,N,L,N ×2, 120 ms) iguais aos passos dos M_TILT_*");
        bool jump_ok = nd == 29;
        for (int i = 0; jump_ok && i < 4; ++i) {
            const Step& q = dn[20 + i];
            int f = i % 2 == 0 ? 60 : 45;
            if (q.n != 12 || q.pause_ms != 100 || q.speed != 0) { jump_ok = false; break; }
            for (int leg = 0; leg < 6; ++leg)
                if (q.a[2 * leg].motor != leg * 3 + 2 || q.a[2 * leg].deg != f || q.a[2 * leg + 1].motor != leg * 3 + 1 || q.a[2 * leg + 1].deg != f) jump_ok = false;
        }
        CHECK(jump_ok, "DANCE 20-23: pulo: foot das 6 patas a 60 e a 45, ×2, 100 ms");
        static const int wig[5] = {10, -10, 10, -10, 0};
        bool wig_ok = nd == 29;
        for (int i = 0; wig_ok && i < 5; ++i) {
            const Step& q = dn[24 + i];
            if (q.n != 6 || q.pause_ms != 80 || q.speed != 0) { wig_ok = false; break; }
            for (int leg = 0; leg < 6; ++leg) if (q.a[leg].motor != leg * 3 || q.a[leg].deg != HIP0[leg] + wig[i]) wig_ok = false;
        }
        CHECK(wig_ok, "DANCE 24-28: rebolado: todos os quadris hip0 +10, -10, +10, -10, hip0 (80 ms)");
        // simulação a partir da pose em pé: nos passos 0 e 4 só a RF no ar, em 2 e 6 só a LF; todos os outros passos com as 6 no chão (nunca 2 no ar)
        int deg[18];
        stand_pose(deg);
        bool air_ok = true;
        for (int i = 0; i < nd; ++i) {
            for (int j = 0; j < dn[i].n; ++j) deg[dn[i].a[j].motor] = dn[i].a[j].deg;
            int nair = 0, which = -1;
            for (int leg = 0; leg < 6; ++leg) if (leg_air(deg, leg)) { ++nair; which = leg; }
            int want_leg = i >= 8 ? -1 : i % 4 == 0 ? 0 : i % 4 == 2 ? 3 : -1;
            if (nair != (want_leg >= 0 ? 1 : 0) || (want_leg >= 0 && which != want_leg)) air_ok = false;
        }
        CHECK(air_ok, "DANCE: stomp = só a pata do passo no ar (RF em 0 e 4, LF em 2 e 6); nos demais passos as 6 no chão; nunca 2 no ar");
        CHECK(is_stand_pose(deg), "DANCE termina na pose em pé nas 18 juntas");
        stand_pose(deg);
        uint32_t t_dance = est_ms(dn, nd, 30, deg);
        CHECK(t_dance >= 3000 && t_dance <= 9000, "DANCE a speed 30: alguns segundos");
    }
    // --- Velocidade por passo: issue_step escreve o divisor do passo (80) ou o do Spider (30) em cada motor do passo, antes do move
    {
        static const Motion ms[4] = {M_RAISE_RF, M_WAVE_LF, M_LOWER_LF, M_FORWARD};
        FakeRegs fr;
        PwmBank fp;
        fp.init(&fr);
        int stand[18];
        stand_pose(stand);
        for (int m = 0; m < 18; ++m) fp.move(m, static_cast<float>(stand[m]), 0);
        fr.settle();
        Spider fs;
        fs.attach(&fp);
        fs.set_speed(30);
        uint32_t tt = 20000;
        bool div_ok = true;
        int fast_steps = 0, slow_steps = 0;
        uint32_t eta_got = 0, eta_want = 0;
        for (int mi = 0; mi < 4; ++mi) {
            Step ref[Spider::MAX_STEPS];
            Spider::build(ms[mi], ref, 2);
            CHECK(fs.start(ms[mi], 1, tt), "start do movimento de teste de velocidade");
            int prev = -1, guard = 0;
            for (;;) {
                int k = fs.step_index();
                if (fs.busy() && k != prev) {
                    prev = k;
                    for (int j = 0; j < ref[k].n; ++j) {
                        uint32_t want = PwmBank::divider_for_speed(ref[k].speed ? ref[k].speed : 30);
                        if (fr.reg[ref[k].a[j].motor][2] != want) div_ok = false;
                    }
                    if (ref[k].speed == 80) ++fast_steps; else ++slow_steps;
                    if (mi == 0 && k == 5) {   // RAISE_RF passo 5: tornozelo da RF 55 → -45 a speed 80: o eta usa o divisor novo
                        eta_got = fp.eta_ms(2);
                        eta_want = tt + PwmBank::ramp_ms(PwmBank::angle_to_high_dur(55.f, true), PwmBank::angle_to_high_dur(-45.f, true), PwmBank::divider_for_speed(80)) + 40u;
                    }
                }
                if (!fs.busy() || guard++ > 4000) break;
                tt += 20; fr.settle(); fs.tick(tt);
            }
            CHECK(!fs.busy(), "movimento de teste de velocidade terminou");
            // (o divisor de cada motor do passo já foi conferido acima; o do Spider volta a valer nos passos normais)
            if (mi == 2) CHECK(fs.speed() == 30, "velocidade do Spider continua 30 depois dos passos rápidos");
        }
        CHECK(div_ok, "issue_step: divisor de cada motor do passo = speed do passo (80) ou do Spider (30)");
        CHECK(fast_steps == 1 + 7 + 1 && slow_steps > 0 && eta_got == eta_want && eta_got != 0,
              "passos rápidos: RAISE_RF 1 + WAVE_LF 7 (erguer + 6 balanços) + LOWER_LF 1; eta do tornozelo usa o divisor 80");
    }
    // --- Standby: Spider::sleep()
    {
        FakeRegs sr;
        PwmBank spw;
        spw.init(&sr);
        Spider ss;
        ss.attach(&spw);
        spw.abort_all(false);   // servos ligados
        uint32_t ts = 5000;
        CHECK(!ss.asleep(), "começa acordada");
        CHECK(ss.start(M_TILT_N, 1, ts) && ss.busy(), "em movimento antes de dormir");
        ss.sleep();
        CHECK(ss.asleep() && !ss.busy() && !ss.aborted() && !ss.fault(), "sleep(): dormindo, ocioso, sem marcar tombo nem falha");
        bool off = true;
        for (int c = 0; c < 18; ++c) if (sr.reg[c][3] != 1 || !spw.aborted(c)) off = false;
        CHECK(off, "sleep(): ABORT=1 nos 18 servos");
        static const Motion deny[] = {M_RAISE_RF, M_RAISE_LF, M_WAVE, M_WAVE_LF, M_LOWER_RF, M_LOWER_LF, M_LIE_DOWN, M_LIE, M_FORWARD, M_SLEEP_POSE, M_TILT_N, M_ZERO};
        bool denied = true;
        uint32_t w0 = sr.writes;
        for (unsigned i = 0; i < sizeof deny / sizeof deny[0]; ++i) if (ss.start(deny[i], 1, ts)) denied = false;
        CHECK(denied && !ss.busy() && sr.writes == w0, "dormindo, start() só aceita M_STAND (nenhum outro movimento, nenhuma escrita)");
        // sleep() depois de um tombo não limpa aborted(); wake() dormindo limpa o estado mas NÃO religa os servos
        ss.abort_now();
        ss.sleep();
        CHECK(ss.aborted() && ss.asleep(), "sleep() não mexe em aborted()");
        ss.wake();
        bool still_off = true;
        for (int c = 0; c < 18; ++c) if (sr.reg[c][3] != 1) still_off = false;
        CHECK(!ss.aborted() && !ss.waking() && ss.asleep() && still_off, "wake() dormindo: limpa o tombo, continua dormindo e com os servos soltos");
        // M_STAND acorda: asleep() limpo no start; o passo k religa exatamente o motor do passo
        CHECK(ss.start(M_STAND, 1, ts) && !ss.asleep() && ss.busy() && ss.current() == M_STAND, "dormindo, start(M_STAND) acorda");
        bool rel_ok = true;
        int prev = -1, guard3 = 0;
        for (;;) {
            int k = ss.step_index();
            if (k != prev) {
                prev = k;
                if (k < 18) {
                    int nrel = 0;
                    for (int c = 0; c < 18; ++c) if (sr.reg[c][3] == 0) ++nrel;
                    if (nrel != k + 1) rel_ok = false;
                }
            }
            if (!ss.busy() || guard3++ > 3000) break;
            ts += 20; sr.settle(); ss.tick(ts);
        }
        CHECK(rel_ok && ss.last_completed() == M_STAND, "M_STAND depois de dormir religa um servo por passo (sem soltar nem religar tudo de uma vez)");
        // sleep() não limpa uma falha
        for (int k = 0; k < 18; ++k) sr.temp[k] = 1;   // servos "presos"
        CHECK(ss.start(M_FORWARD, 1, ts), "start FORWARD para provocar falha");
        for (int i = 0; i < 3; ++i) {
            uint32_t e = 0; for (int k = 0; k < 18; ++k) if (spw.eta_ms(k) > e) e = spw.eta_ms(k);
            ts = e + 100; ss.tick(ts);
        }
        CHECK(ss.fault(), "falha provocada");
        ss.sleep();
        CHECK(ss.fault() && ss.asleep() && !ss.busy(), "sleep() não mexe em fault()");
    }
    for (Motion m = M_STAND; m < N_MOTIONS; m = static_cast<Motion>(m + 1)) {
        int k = Spider::build(m, seq);
        CHECK(k > 0 && k <= Spider::MAX_STEPS, "toda motion cabe em MAX_STEPS");
        bool mimica_mv = m == M_RAISE_RF || m == M_RAISE_LF || m == M_WAVE || m == M_WAVE_LF || m == M_LOWER_RF || m == M_LOWER_LF;
        for (int i = 0; i < k; ++i) {
            CHECK(seq[i].speed == 0 || (mimica_mv && seq[i].speed == 80), "velocidade de passo: 0 (a do Spider) ou 80 só nos movimentos rápidos da mímica");
            for (int j = 0; j < seq[i].n; ++j) {
                CHECK(seq[i].a[j].motor < 18, "motor < 18");
                CHECK(seq[i].a[j].deg >= -90 && seq[i].a[j].deg <= 90, "ângulo em ±90");
            }
        }
    }
    int nl = Spider::build(M_LUNGE, seq);
    CHECK(nl == 8, "LUNGE = tilt F + 6 + tilt N");

    // --- stepper não bloqueante
    Spider sp;
    sp.attach(&pwm);
    CHECK(!sp.busy(), "ocioso no início");
    uint32_t t = 10000;
    CHECK(sp.start(M_FORWARD, 2, t), "start forward ×2");
    CHECK(sp.busy() && sp.step_index() == 0, "passo 0 emitido");
    CHECK(!sp.start(M_BACKWARD, 1, t), "não aceita segundo start enquanto ocupado");
    sp.tick(t + 20);
    CHECK(sp.step_index() == 0, "sem STATUS não avança");
    regs.settle();
    sp.tick(t + 40);
    CHECK(sp.step_index() == 1, "avança quando pronto");
    int guard = 0;
    while (sp.busy() && guard++ < 100) { regs.settle(); t += 20; sp.tick(t); }
    CHECK(!sp.busy(), "termina os 2 ciclos");
    CHECK(sp.step_timeouts() == 0, "sem timeouts");

    // timeout: motor nunca "chega" → avança após eta+100 ms e conta
    sp.start(M_TILT_F, 1, t);
    uint32_t eta = 0;
    for (int i = 0; i < 18; ++i) if (pwm.eta_ms(i) > eta) eta = pwm.eta_ms(i);
    sp.tick(eta + 99);
    CHECK(sp.busy(), "antes do timeout continua");
    sp.tick(eta + 100);
    CHECK(!sp.busy() && sp.step_timeouts() == 1, "timeout avança e conta");

    // abort_now: ABORT=1 em todos e fica ocioso; wake religa perna a perna (testado adiante)
    regs.settle();
    sp.start(M_FORWARD, 5, t);
    sp.abort_now();
    CHECK(!sp.busy() && sp.aborted(), "abort_now esvazia");
    for (int i = 0; i < 18; ++i) CHECK(regs.reg[i][3] == 1, "ABORT=1 após abort_now");
    sp.wake();
    for (int i = 0; i < 6; ++i) { t += 100; sp.tick(t); }
    CHECK(!sp.aborted(), "religada após 6 ticks de 100 ms");
    for (int i = 0; i < 18; ++i) CHECK(regs.reg[i][3] == 0, "ABORT=0 após wake");

    // LUNGE força speed 100 e restaura
    sp.set_speed(40);
    sp.start(M_LUNGE, 1, t);
    CHECK(sp.speed() == 100 && regs.reg[0][2] == PwmBank::divider_for_speed(100), "bote a 100");
    guard = 0;
    while (sp.busy() && guard++ < 100) { regs.settle(); t += 20; sp.tick(t); }
    CHECK(sp.speed() == 40 && regs.reg[0][2] == PwmBank::divider_for_speed(40), "velocidade restaurada");

    // stop_after_cycle termina ao fim do ciclo corrente
    sp.start(M_FORWARD, 10, t);
    sp.stop_after_cycle();
    guard = 0;
    while (sp.busy() && guard++ < 100) { regs.settle(); t += 20; sp.tick(t); }
    CHECK(guard <= 8, "parou após um ciclo (6 passos)");

    // stop_after_step (veredito da segurança) termina no fim do passo corrente, não do ciclo
    regs.settle();
    sp.start(M_FORWARD, 10, t);
    regs.settle(); t += 20; sp.tick(t);         // passo 0 → 1
    CHECK(sp.step_index() == 1, "no passo 1");
    sp.stop_after_step();
    regs.settle(); t += 20; sp.tick(t);         // passo 1 concluído → termina
    CHECK(!sp.busy(), "parou após o passo corrente");
    CHECK(sp.step_timeouts() == 1, "sem timeouts novos");

    // bote interrompido por stop_after_step restaura a velocidade
    sp.set_speed(30);
    sp.start(M_LUNGE, 1, t);
    sp.stop_after_step();
    regs.settle(); t += 20; sp.tick(t);
    CHECK(!sp.busy() && sp.speed() == 30, "bote cortado restaura velocidade");

    // wake escalonado: uma perna a cada 100 ms; nada parte enquanto religa
    sp.abort_now();
    CHECK(!sp.start(M_FORWARD, 1, t), "abortado: start recusado");
    sp.wake();
    CHECK(sp.aborted() && sp.waking(), "religando");
    sp.tick(t);                                  // perna 0 imediatamente
    CHECK(regs.reg[0][3] == 0 && regs.reg[1][3] == 0 && regs.reg[2][3] == 0 && regs.reg[3][3] == 1, "perna 0 religada, perna 1 ainda não");
    sp.tick(t + 50);
    CHECK(regs.reg[3][3] == 1, "antes de 100 ms não religa a próxima");
    for (int i = 1; i < 6; ++i) { t += 100; sp.tick(t); }
    CHECK(!sp.aborted() && !sp.waking(), "6 pernas religadas");
    for (int i = 0; i < 18; ++i) CHECK(regs.reg[i][3] == 0, "ABORT=0 em todos após wake");
    CHECK(sp.start(M_FORWARD, 1, t), "aceita start após religar");
    guard = 0; while (sp.busy() && guard++ < 100) { regs.settle(); t += 20; sp.tick(t); }

    // rotação após marcha prefixa a pose de reset (6 passos) — CSpider::RotatelLeft chama Reset()
    sp.start(M_ROTATE_L, 1, t);
    CHECK(sp.step_count() == 12, "reset (6) + rotação (6) após marcha");
    guard = 0; while (sp.busy() && guard++ < 100) { regs.settle(); t += 20; sp.tick(t); }
    sp.start(M_ROTATE_R, 1, t);
    CHECK(sp.step_count() == 6, "rotação após rotação: sem reset");
    guard = 0; while (sp.busy() && guard++ < 100) { regs.settle(); t += 20; sp.tick(t); }

    // falha: 3 passos seguidos em timeout → fault, motion encerra; wake limpa
    uint32_t before = sp.step_timeouts();
    for (int k = 0; k < 18; ++k) regs.temp[k] = 1;   // servos "presos": STATUS nunca fica 1
    sp.start(M_FORWARD, 1, t);
    for (int i = 0; i < 3; ++i) {
        uint32_t e = 0; for (int k = 0; k < 18; ++k) if (pwm.eta_ms(k) > e) e = pwm.eta_ms(k);
        t = e + 100; sp.tick(t);
    }
    CHECK(sp.fault() && !sp.busy(), "3 timeouts seguidos → falha");
    CHECK(sp.step_timeouts() == before + 3, "timeouts contados");
    CHECK(!sp.start(M_FORWARD, 1, t), "em falha: start recusado");
    sp.abort_now(); sp.wake(); for (int i = 0; i < 6; ++i) { t += 100; sp.tick(t); }
    CHECK(!sp.fault(), "wake limpa a falha");

    std::printf("pwm/spider: %d falhas\n", fails);
    return fails ? 1 : 0;
}
