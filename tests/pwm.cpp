// Conversão ângulo→HIGH_DUR igual ao CMotor da Terasic, divisor de velocidade,
// tempo de rampa do IP, tabelas de marcha e o avanço não bloqueante do Spider
// contra um banco de registradores simulado (modela o IP TERASIC_PWM_EX).
#include <cstdio>
#include <cstring>
#include "hal/lwbridge.h"
#include "motor/pwm.h"
#include "motor/spider.h"
#include "fake_regs.h"

using namespace aracno;
using namespace aracno::motor;

static int fails = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FALHA linha %d: %s\n", __LINE__, msg); ++fails; } } while (0)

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

    // --- init escreve TOTAL_DUR, divisor padrão 1700, ABORT 0; NÃO escreve HIGH_DUR (não arma);
    //     semeia o alvo conhecido lendo high_dur_temp (canal 5 "deixado" a +45° por outro processo).
    FakeRegs regs;
    regs.reg[5][1] = 100000; regs.temp[5] = 100000;
    PwmBank pwm;
    pwm.init(&regs);
    for (int i = 0; i < 18; ++i) {
        CHECK(regs.reg[i][0] == 1000000, "TOTAL_DUR = 1 000 000");
        CHECK(regs.reg[i][2] == 1700, "ADJ_SPEED padrão 1700");
        CHECK(regs.reg[i][3] == 0, "ABORT 0");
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
    int ns = Spider::build(M_STAND, seq);
    CHECK(ns == 18 + 1 + 10 + 6, "STAND: 18 init + 1 quadris + 10 joelhos + 6 reset");
    CHECK(seq[0].pause_ms == 100 && seq[0].n == 1 && seq[0].a[0].deg == 0, "init: um motor por passo, 100 ms");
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
    bool prefix_ok = ns >= nz;
    for (int i = 0; i < nz && prefix_ok; ++i) {
        if (seq[i].n != zs[i].n || seq[i].pause_ms != zs[i].pause_ms) { prefix_ok = false; break; }
        for (int j = 0; j < seq[i].n; ++j)
            if (seq[i].a[j].motor != zs[i].a[j].motor || seq[i].a[j].deg != zs[i].a[j].deg) prefix_ok = false;
    }
    CHECK(prefix_ok, "STAND começa com os 18 passos de ZERO");
    // M_LIE = Init + quadris na base + joelho 90/tornozelo 45 nas 6 pernas; nunca ergue (sem passo a 45).
    {
        static const int hipb[6] = {-20, 0, 20, -20, 0, 20};
        Step ls[Spider::MAX_STEPS];
        int nlie = Spider::build(M_LIE, ls);
        CHECK(nlie == 18 + 1 + 1, "LIE: 18 init + 1 quadris + 1 joelhos/tornozelos");
        bool lie_ok = nlie == 20;
        for (int i = 0; i < nz && lie_ok; ++i) {
            if (ls[i].n != zs[i].n || ls[i].pause_ms != zs[i].pause_ms || ls[i].a[0].motor != zs[i].a[0].motor || ls[i].a[0].deg != zs[i].a[0].deg) lie_ok = false;
        }
        CHECK(lie_ok, "LIE começa com os 18 passos de ZERO");
        bool hip_ok = nlie == 20 && ls[18].n == 6;
        for (int i = 0; hip_ok && i < 6; ++i) {
            if (ls[18].a[i].motor != i * 3 || ls[18].a[i].deg != hipb[i]) hip_ok = false;
        }
        CHECK(hip_ok, "LIE: 6 quadris na base (HIP_F/HIP_M/HIP_B pela perna)");
        bool kn_ok = nlie == 20 && ls[19].n == 12;
        int nknee = 0, nankle = 0;
        for (int j = 0; kn_ok && j < ls[19].n; ++j) {
            int joint = ls[19].a[j].motor % 3;
            if (joint == 1 && ls[19].a[j].deg == 90) ++nknee;
            else if (joint == 2 && ls[19].a[j].deg == 45) ++nankle;
            else kn_ok = false;
        }
        CHECK(kn_ok && nknee == 6 && nankle == 6, "LIE: 6 joelhos a 90 e 6 tornozelos a 45");
        // os 19 primeiros passos (init + quadris) são os mesmos do STAND
        bool pre_ok = nlie == 20 && ns >= 19;
        Step ss[Spider::MAX_STEPS];
        Spider::build(M_STAND, ss);
        for (int i = 0; pre_ok && i < 19; ++i) {
            if (ss[i].n != ls[i].n || ss[i].pause_ms != ls[i].pause_ms) { pre_ok = false; break; }
            for (int j = 0; j < ss[i].n; ++j)
                if (ss[i].a[j].motor != ls[i].a[j].motor || ss[i].a[j].deg != ls[i].a[j].deg) pre_ok = false;
        }
        CHECK(pre_ok, "LIE e STAND compartilham os 19 primeiros passos (init + quadris)");
    }
    // M_RAISE_RF/LF/WAVE = CSpider::ByeBye (motor = perna*3 + junta; RF=0, LF=3; hip=0, knee=1, ankle=2).
    {
        struct A { int motor, deg; };
        Step rr[Spider::MAX_STEPS], rl[Spider::MAX_STEPS], rw[Spider::MAX_STEPS];
        int nrr = Spider::build(M_RAISE_RF, rr);
        int nrl = Spider::build(M_RAISE_LF, rl);
        int nw = Spider::build(M_WAVE, rw);
        CHECK(nrr == 4 && nrl == 4 && nw == 6, "RAISE_RF/LF = 4 passos; WAVE = 6 passos");
        if (nrr == 4 && nrl == 4 && nw == 6) {
            // passo 1: LB.hip(15)=0, RB.hip(6)=0, LM.hip(12)=20, RM.hip(3)=20
            static const A s1[4] = {{15, 0}, {6, 0}, {12, 20}, {3, 20}};
            // passo 2: foot = ankle e depois knee, nesta ordem: LM(12) 45, LB(15) 65, RM(3) 45, RB(6) 65
            static const A s2[8] = {{14, 45}, {13, 45}, {17, 65}, {16, 65}, {5, 45}, {4, 45}, {8, 65}, {7, 65}};
            bool ok1 = rr[0].n == 4, ok2 = rr[1].n == 8;
            for (int i = 0; ok1 && i < 4; ++i) if (rr[0].a[i].motor != s1[i].motor || rr[0].a[i].deg != s1[i].deg) ok1 = false;
            for (int i = 0; ok2 && i < 8; ++i) if (rr[1].a[i].motor != s2[i].motor || rr[1].a[i].deg != s2[i].deg) ok2 = false;
            CHECK(ok1, "RAISE_RF passo 1: quadris LB 0, RB 0, LM 20, RM 20");
            CHECK(ok2, "RAISE_RF passo 2: apoios LM 45, LB 65, RM 45, RB 65");
            CHECK(rr[2].n == 1 && rr[2].a[0].motor == 1 && rr[2].a[0].deg == 60, "RAISE_RF passo 3: RF joelho 60");
            CHECK(rr[3].n == 1 && rr[3].a[0].motor == 2 && rr[3].a[0].deg == -45, "RAISE_RF passo 4: RF tornozelo -45");
            CHECK(rl[2].n == 1 && rl[2].a[0].motor == 10 && rl[2].a[0].deg == 60, "RAISE_LF passo 3: LF joelho 60");
            CHECK(rl[3].n == 1 && rl[3].a[0].motor == 11 && rl[3].a[0].deg == -45, "RAISE_LF passo 4: LF tornozelo -45");
            bool same12 = true, wave4 = true;
            for (int i = 0; i < 2; ++i) {
                if (rl[i].n != rr[i].n || rl[i].pause_ms != rr[i].pause_ms) same12 = false;
                for (int j = 0; j < rr[i].n; ++j)
                    if (rl[i].a[j].motor != rr[i].a[j].motor || rl[i].a[j].deg != rr[i].a[j].deg) same12 = false;
            }
            CHECK(same12, "RAISE_LF: passos 1-2 idênticos aos de RAISE_RF");
            for (int i = 0; i < 4; ++i) {
                if (rw[i].n != rr[i].n || rw[i].pause_ms != rr[i].pause_ms) wave4 = false;
                for (int j = 0; j < rr[i].n; ++j)
                    if (rw[i].a[j].motor != rr[i].a[j].motor || rw[i].a[j].deg != rr[i].a[j].deg) wave4 = false;
            }
            CHECK(wave4, "WAVE: 4 primeiros passos iguais a RAISE_RF");
            CHECK(rw[4].n == 1 && rw[4].a[0].motor == 0 && rw[4].a[0].deg == 10, "WAVE passo 5: RF quadril 10");
            CHECK(rw[5].n == 1 && rw[5].a[0].motor == 0 && rw[5].a[0].deg == -30, "WAVE passo 6: RF quadril -30");
        }
    }
    // M_WAVE_LF = ByeBye espelhado: mesmos 6 passos e graus do M_WAVE, trocando RF(0..2) por LF(9..11) nos passos 3-6.
    // Os servos 0-8 são espelhados por motor (CMotor::Move / PwmBank::move), os 9-17 não: o mesmo ângulo é a imagem espelhada.
    {
        Step rw[Spider::MAX_STEPS], lw[Spider::MAX_STEPS];
        int nw = Spider::build(M_WAVE, rw);
        int nl = Spider::build(M_WAVE_LF, lw);
        CHECK(nw == 6 && nl == 6, "WAVE_LF = 6 passos como o WAVE");
        if (nw == 6 && nl == 6) {
            bool prep = true, mirror = true, only_lf = true;
            for (int i = 0; i < 2; ++i) {   // passos 1-2 (wave_prep): idênticos
                if (lw[i].n != rw[i].n || lw[i].pause_ms != rw[i].pause_ms) prep = false;
                for (int j = 0; j < rw[i].n; ++j)
                    if (lw[i].a[j].motor != rw[i].a[j].motor || lw[i].a[j].deg != rw[i].a[j].deg) prep = false;
            }
            for (int i = 2; i < 6; ++i) {   // passos 3-6: RF → LF, mesmo ângulo
                if (lw[i].n != rw[i].n || lw[i].pause_ms != rw[i].pause_ms) { mirror = false; continue; }
                for (int j = 0; j < rw[i].n; ++j) {
                    if (lw[i].a[j].motor != rw[i].a[j].motor + 9 || lw[i].a[j].deg != rw[i].a[j].deg) mirror = false;
                    if (lw[i].a[j].motor / 3 != 3) only_lf = false;
                }
            }
            CHECK(prep, "WAVE_LF: passos 1-2 (wave_prep) iguais aos do WAVE");
            CHECK(mirror, "WAVE_LF: passos 3-6 = WAVE com RF → LF (motor + 9, mesmo ângulo)");
            CHECK(only_lf, "WAVE_LF: passos 3-6 mexem só na LF (motores 9-11)");
            CHECK(lw[2].a[0].motor == 10 && lw[2].a[0].deg == 60 && lw[3].a[0].motor == 11 && lw[3].a[0].deg == -45, "WAVE_LF passos 3-4: LF joelho 60, tornozelo -45");
            CHECK(lw[4].n == 1 && lw[4].a[0].motor == 9 && lw[4].a[0].deg == 10, "WAVE_LF passo 5: LF quadril 10");
            CHECK(lw[5].n == 1 && lw[5].a[0].motor == 9 && lw[5].a[0].deg == -30, "WAVE_LF passo 6: LF quadril -30");
            // RF não se mexe depois da preparação (nem como apoio): nenhuma atribuição aos motores 0-2
            bool rf_still = true;
            for (int i = 0; i < 6; ++i) for (int j = 0; j < lw[i].n; ++j) if (lw[i].a[j].motor < 3) rf_still = false;
            CHECK(rf_still, "WAVE_LF: a RF não recebe nenhuma atribuição");
        }
    }
    // M_LOWER_LF = CSpider::Reset espelhado: pares (LF,RB), (LM,RM), (LB,RF) — LF volta à pose em pé no 1º par,
    // antes de qualquer outra perna ir a KNEE_UP. M_SLEEP_POSE = Reset original (RF,LB), (RM,LM), (RB,LF).
    {
        Step ll[Spider::MAX_STEPS], sl[Spider::MAX_STEPS];
        int nll = Spider::build(M_LOWER_LF, ll);
        int nsl = Spider::build(M_SLEEP_POSE, sl);
        CHECK(nll == 6 && nsl == 6, "LOWER_LF e SLEEP_POSE = 6 passos (3 pares × 2)");
        if (nll == 6 && nsl == 6) {
            // 1º par (LF=3, RB=2): joelho 60, quadril base (LF -20, RB 20), tornozelo 45; depois joelho 45
            static const int exp0[6][2] = {{10, 60}, {7, 60}, {9, -20}, {6, 20}, {11, 45}, {8, 45}};
            bool ok0 = ll[0].n == 6;
            for (int i = 0; ok0 && i < 6; ++i) if (ll[0].a[i].motor != exp0[i][0] || ll[0].a[i].deg != exp0[i][1]) ok0 = false;
            CHECK(ok0, "LOWER_LF passo 1: LF (hip -20, knee 60, ankle 45) e RB no mesmo par");
            CHECK(ll[1].n == 2 && ll[1].a[0].motor == 10 && ll[1].a[0].deg == 45 && ll[1].a[1].motor == 7 && ll[1].a[1].deg == 45,
                  "LOWER_LF passo 2: joelhos LF e RB a 45");
            // nenhuma outra perna sobe (joelho 60) antes do passo 2 terminar
            bool only_pair = true;
            for (int i = 0; i < 2; ++i)
                for (int j = 0; j < ll[i].n; ++j) if (ll[i].a[j].motor / 3 != 3 && ll[i].a[j].motor / 3 != 2) only_pair = false;
            CHECK(only_pair, "LOWER_LF: só LF e RB se movem nos 2 primeiros passos");
            // M_SLEEP_POSE inalterado: 1º par = RF (0) e LB (5); LF só no último par
            bool sleep_first = sl[0].n == 6 && sl[0].a[0].motor == 1 && sl[0].a[1].motor == 16 && sl[0].a[2].motor == 0 && sl[0].a[3].motor == 15;
            CHECK(sleep_first, "SLEEP_POSE: 1º par = RF e LB (inalterado)");
            bool lf_late = true;
            for (int i = 0; i < 4; ++i) for (int j = 0; j < sl[i].n; ++j) if (sl[i].a[j].motor / 3 == 3) lf_late = false;
            CHECK(lf_late, "SLEEP_POSE: LF só desce a partir do 3º par");
            // mesmos 18 destinos finais: o conjunto de (motor, ângulo do passo "joelho 45") cobre as 6 pernas nos dois
            int cnt[2] = {0, 0};
            for (int i = 0; i < 6; ++i) {
                for (int j = 0; j < ll[i].n; ++j) if (ll[i].a[j].deg == 45 && ll[i].a[j].motor % 3 == 1) cnt[0] |= 1 << (ll[i].a[j].motor / 3);
                for (int j = 0; j < sl[i].n; ++j) if (sl[i].a[j].deg == 45 && sl[i].a[j].motor % 3 == 1) cnt[1] |= 1 << (sl[i].a[j].motor / 3);
            }
            CHECK(cnt[0] == 0x3F && cnt[1] == 0x3F, "as 6 pernas terminam com joelho 45 nos dois");
        }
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
