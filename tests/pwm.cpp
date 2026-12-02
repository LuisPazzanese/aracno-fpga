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
// (apoio que subiu: 60 > 45; X erguida: 60 > -45; no chão joelho == tornozelo, qualquer foot, inclusive a inclinação).
// Devolve máscara de invariantes violados: 1 = pôr o joelho em 60 (subir; exceto foot 60 = tornozelo também a 60) parte de joelho < 60; 2 = ao subir uma pata (que não é a X) as outras 5 têm o mesmo foot;
// 4 = pousar com foot igual ao das demais (exceto a X pousando na descida, sobre o corpo ainda inclinado); 8 = 2 patas no ar ao mesmo tempo;
// 16 = quadril só gira com o pé daquela pata fora do chão.
static bool leg_air(const int* st, int leg) { return st[leg * 3 + 1] > st[leg * 3 + 2]; }
static unsigned physics(const Step* sq, int n, int x, bool lower, int* st) {
    unsigned bad = 0;
    for (int i = 0; i < n; ++i) {
        int before[18], after[18];
        for (int m = 0; m < 18; ++m) before[m] = after[m] = st[m];
        for (int j = 0; j < sq[i].n; ++j) after[sq[i].a[j].motor] = sq[i].a[j].deg;
        int nair = 0;
        for (int leg = 0; leg < 6; ++leg) {
            bool ab = leg_air(before, leg), aa = leg_air(after, leg);
            if (aa) ++nair;
            if (!ab && aa) {   // subiu
                if (leg != x) {
                    int f = -1;
                    for (int o = 0; o < 6; ++o) {
                        if (o == leg) continue;
                        int kn = before[o * 3 + 1], an = before[o * 3 + 2];
                        if (leg_air(before, o) || kn != an || (f >= 0 && kn != f)) bad |= 2;
                        f = kn;
                    }
                }
            }
            if (ab && !aa) {   // pousou
                bool exempt = lower && leg == x;
                int f = after[leg * 3 + 1];
                if (after[leg * 3 + 2] != f) bad |= 4;
                for (int o = 0; !exempt && o < 6; ++o)
                    if (o != leg && (leg_air(after, o) || after[o * 3 + 1] != f || after[o * 3 + 2] != f)) bad |= 4;
            }
        }
        for (int j = 0; j < sq[i].n; ++j) {   // pôr um joelho em KNEE_UP (com o tornozelo fora de 60) parte de joelho < KNEE_UP
            int mo = sq[i].a[j].motor;
            if (mo % 3 == 1 && sq[i].a[j].deg == 60 && after[mo + 1] != 60 && before[mo] >= 60) bad |= 1;
        }
        if (nair > 1) bad |= 8;
        for (int j = 0; j < sq[i].n; ++j) {
            int mo = sq[i].a[j].motor;
            if (mo % 3 == 0 && sq[i].a[j].deg != before[mo] && !leg_air(before, mo / 3)) bad |= 16;
        }
        for (int m = 0; m < 18; ++m) st[m] = after[m];
    }
    return bad;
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
    // --- Mímica: transferência de peso (shift_weight), erguer, 3 balanços, descida gentil. Motor = perna*3 + junta (RF=0 … LB=5; hip=0, knee=1, ankle=2).
    {
        static const int HIP0[6] = {-20, 0, 20, -20, 0, 20};
        static const int BACK_H[4] = {0, 55, 60, 65}, BACK_F[4] = {0, 65, 75, 85};   // BX, BO: KNEE_DOWN + (DANCE + d)/2 e KNEE_DOWN + DANCE + d
        static const int MID_H[4] = {0, 45, 47, 50},  MID_F[4] = {0, 45, 50, 55};    // MX, MO, O: KNEE_DOWN + d/4 e KNEE_DOWN + d/2
        static const int HIP_O[4] = {0, -20, -25, -30};                               // O: HIP_F - d/2
        const int xs[2] = {0, 3};                                                     // RF, LF
        Step st[Spider::MAX_STEPS], wv[Spider::MAX_STEPS], lw[Spider::MAX_STEPS], tmp[Spider::MAX_STEPS];
        unsigned bad_all = 0;

        for (int xi = 0; xi < 2; ++xi) {
            const int x = xs[xi], ob = x == 0 ? 3 : 0;
            Motion raise = x == 0 ? M_RAISE_RF : M_RAISE_LF;
            Motion wave = x == 0 ? M_WAVE : M_WAVE_LF;
            Motion lower = x == 0 ? M_LOWER_RF : M_LOWER_LF;
            const int legs[5] = {x + 2, ob + 2, x + 1, ob + 1, ob};   // BX, BO, MX, MO, O
            for (int lvl = 1; lvl <= 3; ++lvl) {
                int nr = Spider::build(raise, st, lvl);
                CHECK(nr == 20, "RAISE: 1 re-nivela + 5 patas × 3 passos + 2 de inclinação + 2 de erguer = 20");
                bool ok = nr == 20;
                const Step& rl0 = st[0];
                ok = ok && rl0.n == 10 && rl0.pause_ms == 150;
                for (int k = 0; ok && k < 5; ++k)
                    if (rl0.a[2 * k].motor != legs[k] * 3 + 2 || rl0.a[2 * k].deg != 45 || rl0.a[2 * k + 1].motor != legs[k] * 3 + 1 || rl0.a[2 * k + 1].deg != 45) ok = false;
                for (int k = 0; ok && k < 5; ++k) {
                    int leg = legs[k];
                    int hip = k < 2 ? 0 : k < 4 ? 20 : HIP_O[lvl];
                    const Step& u = st[1 + 3 * k];
                    const Step& h = st[2 + 3 * k];
                    const Step& dn = st[3 + 3 * k];
                    if (u.n != 1 || u.pause_ms != 150 || u.a[0].motor != leg * 3 + 1 || u.a[0].deg != 60) ok = false;
                    if (h.n != 1 || h.pause_ms != 150 || h.a[0].motor != leg * 3 || h.a[0].deg != hip) ok = false;
                    if (dn.n != 2 || dn.pause_ms != 150 || dn.a[0].motor != leg * 3 + 2 || dn.a[0].deg != 45 ||
                        dn.a[1].motor != leg * 3 + 1 || dn.a[1].deg != 45) ok = false;
                }
                CHECK(ok, "shift_weight: re-nivela (foot 45 nas 5 de apoio) e depois uma pata por vez (BX, BO, MX, MO, O): joelho 60, quadril no alvo, pouso em joelho/tornozelo 45; 150 ms cada");
                bool tilt_ok = nr == 20;
                for (int t = 0; tilt_ok && t < 2; ++t) {   // passo 15 = metade, 16 = total; 10 atribuições (tornozelo e joelho de BX, BO, MX, MO, O)
                    const Step& q = st[16 + t];
                    if (q.n != 10 || q.pause_ms != 150) { tilt_ok = false; break; }
                    for (int k = 0; k < 5; ++k) {
                        int f = k < 2 ? (t == 0 ? BACK_H[lvl] : BACK_F[lvl]) : (t == 0 ? MID_H[lvl] : MID_F[lvl]);
                        if (q.a[2 * k].motor != legs[k] * 3 + 2 || q.a[2 * k].deg != f || q.a[2 * k + 1].motor != legs[k] * 3 + 1 || q.a[2 * k + 1].deg != f) tilt_ok = false;
                    }
                }
                CHECK(tilt_ok, "shift_weight: 2 passos de inclinação (metade e total, passos 16-17) com as 6 no chão, 150 ms, sem mexer quadril");
                CHECK(nr == 20 && st[18].n == 1 && st[18].pause_ms == 200 && st[18].a[0].motor == x * 3 + 1 && st[18].a[0].deg == 60 &&
                      st[19].n == 1 && st[19].pause_ms == 200 && st[19].a[0].motor == x * 3 + 2 && st[19].a[0].deg == -45,
                      "raise_front: joelho 60 e tornozelo -45 da pata X, 200 ms cada");
                bool only_support = true;
                for (int i = 0; i < 18; ++i)
                    for (int j = 0; j < st[i].n; ++j) {
                        int leg = st[i].a[j].motor / 3;
                        if (leg == x || (i >= 1 && i < 16 && leg != legs[(i - 1) / 3])) only_support = false;
                    }
                CHECK(only_support, "shift_weight: os passos 1-15 mexem só na pata do passo; a X não se mexe antes de erguer");

                // WAVE = shift_weight + raise_front + 3 balanços de quadril de X: HIP_F+20 (0°) e HIP_F (-20), 20° de amplitude
                int nw = Spider::build(wave, wv, lvl);
                CHECK(nw == 26, "WAVE: 20 (como RAISE) + 6 balanços");
                bool same = nw == 26;
                for (int i = 0; same && i < 20; ++i) {
                    if (wv[i].n != st[i].n || wv[i].pause_ms != st[i].pause_ms) { same = false; break; }
                    for (int j = 0; j < st[i].n; ++j) if (wv[i].a[j].motor != st[i].a[j].motor || wv[i].a[j].deg != st[i].a[j].deg) same = false;
                }
                CHECK(same, "WAVE: os 20 primeiros passos = RAISE");
                bool sw = nw == 26;
                for (int k = 0; sw && k < 6; ++k) {
                    const Step& q = wv[20 + k];
                    if (q.n != 1 || q.pause_ms != 0 || q.a[0].motor != x * 3 || q.a[0].deg != (k % 2 == 0 ? 0 : -20)) sw = false;
                }
                CHECK(sw, "WAVE: 3 balanços do quadril de X, 0° e -20°, um por passo, begin(0)");

                // LOWER (18 passos): quadril de X (200); tornozelo e joelho de X (200); re-nivela as 5 (150); depois O, MO, MX, BO, BX: joelho 60, quadril base, joelho/tornozelo 45 (150)
                int nl = Spider::build(lower, lw, lvl);
                CHECK(nl == 18, "LOWER: 2 (X) + 1 (re-nivela) + 5 patas × 3 = 18 passos");
                const int lorder[5] = {ob, ob + 1, x + 1, ob + 2, x + 2};
                bool lok = nl == 18 &&
                           lw[0].n == 1 && lw[0].pause_ms == 200 && lw[0].a[0].motor == x * 3 && lw[0].a[0].deg == HIP0[x] &&
                           lw[1].n == 2 && lw[1].pause_ms == 200 && lw[1].a[0].motor == x * 3 + 2 && lw[1].a[0].deg == 45 && lw[1].a[1].motor == x * 3 + 1 && lw[1].a[1].deg == 45 &&
                           lw[2].n == 10 && lw[2].pause_ms == 150;
                for (int k = 0; lok && k < 5; ++k)   // re-nivela: foot 45 nas 5 de apoio, nenhum quadril
                    if (lw[2].a[2 * k].motor != lorder[k] * 3 + 2 || lw[2].a[2 * k].deg != 45 || lw[2].a[2 * k + 1].motor != lorder[k] * 3 + 1 || lw[2].a[2 * k + 1].deg != 45) lok = false;
                for (int k = 0; lok && k < 5; ++k) {
                    int leg = lorder[k];
                    const Step& u = lw[3 + 3 * k];
                    const Step& h = lw[4 + 3 * k];
                    const Step& dn = lw[5 + 3 * k];
                    if (u.n != 1 || u.pause_ms != 150 || u.a[0].motor != leg * 3 + 1 || u.a[0].deg != 60) lok = false;
                    if (h.n != 1 || h.pause_ms != 150 || h.a[0].motor != leg * 3 || h.a[0].deg != HIP0[leg]) lok = false;
                    if (dn.n != 2 || dn.pause_ms != 150 || dn.a[0].motor != leg * 3 + 2 || dn.a[0].deg != 45 || dn.a[1].motor != leg * 3 + 1 || dn.a[1].deg != 45) lok = false;
                }
                CHECK(lok, "LOWER: X desce (quadril; tornozelo+joelho), re-nivela as 5, depois O, MO, MX, BO, BX: joelho 60, quadril base, joelho/tornozelo 45");

                // pose final e invariantes físicos (RAISE/WAVE seguido de LOWER): as 18 juntas voltam a (hip0, 45, 45)
                for (int pass = 0; pass < 2; ++pass) {
                    int deg[18];
                    for (int m = 0; m < 18; ++m) deg[m] = m % 3 == 0 ? HIP0[m / 3] : 45;
                    int n1 = Spider::build(pass ? wave : raise, tmp, lvl);
                    bad_all |= physics(tmp, n1, x, false, deg);
                    int n2 = Spider::build(lower, tmp, lvl);
                    bad_all |= physics(tmp, n2, x, true, deg);
                    bool fin = true;
                    for (int m = 0; m < 18; ++m) if (deg[m] != (m % 3 == 0 ? HIP0[m / 3] : 45)) fin = false;
                    CHECK(fin, "RAISE/WAVE seguido de LOWER devolve as 18 juntas à pose em pé");
                }
            }
            // M_LOWER_* cortado depois da X descer (passos 0-1, corpo ainda inclinado) e novo RAISE: o re-nivelar inicial do shift_weight evita partir de foot 65+d
            for (int lvl = 1; lvl <= 3; ++lvl) {
                int deg[18];
                for (int m = 0; m < 18; ++m) deg[m] = m % 3 == 0 ? HIP0[m / 3] : 45;
                Spider::build(raise, tmp, lvl);
                bad_all |= physics(tmp, 18, x, false, deg);    // transferência concluída (X ainda no chão)
                Spider::build(lower, tmp, lvl);
                bad_all |= physics(tmp, 2, x, true, deg);      // LOWER cortado após 2 passos
                int n1 = Spider::build(raise, tmp, lvl);
                bad_all |= physics(tmp, n1, x, false, deg);    // novo RAISE a partir do corpo inclinado
            }
            // os níveis diferem (nível 3 ≠ nível 1)
            Step a1[Spider::MAX_STEPS], a3[Spider::MAX_STEPS];
            int n1 = Spider::build(raise, a1, 1), n3 = Spider::build(raise, a3, 3);
            bool diff = n1 == n3;
            bool any = false;
            for (int i = 0; i < n1; ++i) for (int j = 0; j < a1[i].n; ++j) if (a1[i].a[j].deg != a3[i].a[j].deg) any = true;
            CHECK(diff && any, "nível 3 move mais que o nível 1 (mesmos passos, ângulos diferentes)");
        }
        CHECK(!(bad_all & 1), "físico: toda subida de pata parte de joelho < KNEE_UP (não estende a perna ao 'levantar')");
        CHECK(!(bad_all & 2), "físico: ao tirar uma pata de apoio do chão, as outras 5 têm o mesmo foot (nenhuma pendurada)");
        CHECK(!(bad_all & 4), "físico: nenhuma pata pousa com foot diferente do das demais");
        CHECK(!(bad_all & 8), "físico: nunca 2 patas no ar ao mesmo tempo");
        CHECK(!(bad_all & 16), "físico: o quadril só gira com o pé daquela pata fora do chão");
        // nível 1 = ângulos da Terasic (ByeBye passos 1-2): quadris de trás HIP_B-20 (RB: motor 6 = 0), meio HIP_M+20 (RM: motor 3 = 20), pés de trás 65 e do meio 45 no total
        Step t1[Spider::MAX_STEPS];
        Spider::build(M_RAISE_RF, t1, 1);
        CHECK(t1[2].a[0].motor == 6 && t1[2].a[0].deg == 0 && t1[17].a[0].motor == 8 && t1[17].a[0].deg == 65 &&
              t1[8].a[0].motor == 3 && t1[8].a[0].deg == 20 && t1[17].a[4].motor == 5 && t1[17].a[4].deg == 45,
              "nível 1: ângulos da Terasic (RB quadril 0, pé 65; RM quadril 20, pé 45)");
        // o padrão (sem argumento) é o nível 2
        Step d2[Spider::MAX_STEPS], e2[Spider::MAX_STEPS];
        Spider::build(M_RAISE_RF, d2);
        Spider::build(M_RAISE_RF, e2, 2);
        CHECK(d2[17].a[0].deg == 75 && d2[17].a[0].deg == e2[17].a[0].deg, "padrão = nível 2 (pé de trás 75)");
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
            while (sa.step_index() < 17 && g++ < 2000) { ta += 20; sa.tick(ta); }
            CHECK(ar.reg[8][1] == PwmBank::angle_to_high_dur(85.f, true) && ar.reg[7][1] == PwmBank::angle_to_high_dur(85.f, true),
                  "start() usa o nível do set_apoio (nível 3: pé da RB a 85)");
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
    for (Motion m = M_STAND; m < N_MOTIONS; m = static_cast<Motion>(m + 1)) {
        int k = Spider::build(m, seq);
        CHECK(k > 0 && k <= Spider::MAX_STEPS, "toda motion cabe em MAX_STEPS");
        for (int i = 0; i < k; ++i)
            for (int j = 0; j < seq[i].n; ++j) {
                CHECK(seq[i].a[j].motor < 18, "motor < 18");
                CHECK(seq[i].a[j].deg >= -90 && seq[i].a[j].deg <= 90, "ângulo em ±90");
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
