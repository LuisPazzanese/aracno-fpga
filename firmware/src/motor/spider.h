#pragma once
#include <stdint.h>
#include "motor/pwm.h"

namespace aracno { namespace motor {

// Marcha da Terasic (CSpider.cpp) convertida em sequências de passos NÃO bloqueantes:
// cada passo escreve ângulos em até 18 motores e termina quando todos reportam
// STATUS bit0 (ou por timeout derivado da rampa). A camada de segurança pode
// interromper entre passos (stop) ou imediatamente (abort_now → ABORT em todos).
//
// Pernas (CSpider.h LEG_ID): RF=0 RM=1 RB=2 LF=3 LM=4 LB=5; juntas Hip=0 Knee=1 Ankle=2;
// motor = perna*3 + junta (CSpider::CSpider szMotorID). Tripé 1 = RF,LM,RB; tripé 2 = LF,RM,LB.
enum Motion {
    M_NONE = 0,
    M_STAND,        // dobra até a pose deitada (no lugar do Init a 0°) + Standup + Reset + teste de cada pata (46 passos)
    M_FORWARD,      // MoveForward
    M_BACKWARD,     // MoveBackward
    M_ROTATE_L,     // RotatelLeft
    M_ROTATE_R,     // RotatelRight
    M_TILT_F, M_TILT_B, M_TILT_L, M_TILT_R, M_TILT_N,
    M_CROUCH,       // corpo baixo [A AJUSTAR NO LAB]
    M_LUNGE,        // TiltForward + 1 ciclo de MoveForward + TiltNone, velocidade 100
    M_SLEEP_POSE,   // Reset (pose neutra em pé)
    M_ZERO,         // CSpider::Init sozinho: 18 juntas a 0° (1,5 ms), uma por vez; encaixe de braços (horn)
    M_LIE,          // dobra até a pose deitada (início do Standup): barriga no chão (joelho 90°, tornozelo 45°), sem erguer
    // Mímica (S13). Porte de CSpider::ByeBye (CSpider.cpp:564-591), mas rápido e com "balanço": preparo da pata do meio do lado (prep),
    // inclinação diagonal do corpo com as 6 patas no chão (lean; nível = set_apoio) e só então a pata da frente sobe. Voltar à pose em pé = M_LOWER_RF (RF no ar) ou M_LOWER_LF (LF no ar).
    M_RAISE_RF,     // prep (3 passos) + lean (1) + levantar a pata da frente direita (2: joelho 60, tornozelo -45) = 6 passos
    M_RAISE_LF,     // igual a M_RAISE_RF com a pata da frente esquerda
    M_WAVE,         // ByeBye completo num único start: M_RAISE_RF + 3 balanços do quadril (HIP_F+20 ↔ HIP_F-20) = 12 passos; start(M_WAVE, 1)
    M_LOWER_LF,     // descida da LF (6 passos): LF desce no lugar, o corpo desfaz a inclinação e a pata do meio volta à base; fim = pose em pé do Reset
    // --costas (câmera atrás da aranha): ByeBye espelhado, mesmos ângulos com a LF (os servos 0-8 já são espelhados em CMotor::Move,
    // CMotor.cpp:132-135 / pwm.cpp:16, então o mesmo ângulo nos dois lados = imagem espelhada). Voltar à pose em pé = M_LOWER_LF (LF no ar).
    M_WAVE_LF,      // igual a M_WAVE com a pata da frente esquerda; start(M_WAVE_LF, 1)
    M_LOWER_RF,     // descida da RF (par de M_LOWER_LF)
    M_LIE_DOWN,     // de pé → deitada: joelhos das 6 patas de 45° a 90° em passos de 5° com tornozelo 45 (o inverso do Standup; 9 passos); fim = pose do M_LIE
    M_DANCE,        // dança (DEMO_Dance da Terasic sem rolar, marcha nem girar): stomps, "sim", "não", pulo, rebolado; parte e termina em pé; 29 passos
    N_MOTIONS
};

struct Assign { uint8_t motor; int8_t deg; };
struct Step {
    uint8_t n;          // nº de atribuições
    Assign a[18];
    uint16_t pause_ms;  // espera extra após ficar pronto (CSpider::Init usa 100 ms)
    uint8_t speed;      // velocidade (0..100) só deste passo; 0 = a do Spider (set_speed). Só passos que mexem numa pata já no ar usam a rápida
};

class Spider {
public:
    static const int MAX_STEPS = 48;

    Spider();
    void attach(PwmBank* pwm) { pwm_ = pwm; }
    // Inicia um movimento com `repeats` ciclos. false se já há movimento em curso.
    bool start(Motion m, uint8_t repeats, uint32_t now_ms);
    // Avança a sequência. Chamar a cada ciclo do laço (20 ms).
    void tick(uint32_t now_ms);
    bool busy() const { return motion_ != M_NONE; }
    Motion current() const { return motion_; }
    // Último movimento que terminou TODOS os passos (não abortado nem cortado pela segurança).
    Motion last_completed() const { return last_completed_; }
    // Termina ao fim do ciclo corrente (não inicia novo repeat). Para STOP vindo do cérebro.
    void stop_after_cycle() { repeats_ = 1; }
    // Termina ao fim do PASSO corrente (≤ 1 rampa). Para vereditos da segurança (borda, obstáculo).
    void stop_after_step() { stop_step_ = true; }
    // Corta na hora: ABORT=1 em todos os servos e descarta a sequência.
    void abort_now();
    // Standby: ABORT=1 em todos os servos (solta tudo; a aranha já deve estar deitada) e descarta a sequência. NÃO é um tombo: aborted()/fault()
    // ficam como estão. Enquanto asleep(), start() só aceita M_STAND (que religa cada servo no seu passo e limpa asleep()).
    void sleep();
    bool asleep() const { return asleep_; }
    // Inicia a reativação escalonada: uma perna (3 servos) por tick(), como CSpider::WakeUp.
    // aborted() só volta a false quando as 6 pernas foram religadas.
    void wake();
    bool aborted() const { return aborted_; }
    bool waking() const { return wake_leg_ < 6; }
    // ≥ FAULT_TIMEOUTS passos seguidos sem STATUS: FPGA/servo fora. Fica true até wake().
    bool fault() const { return fault_; }
    static const uint32_t FAULT_TIMEOUTS = 3;
    // Nível da inclinação (lean) antes de erguer uma pata da frente: 1 = 8°, 2 = 12° (padrão), 3 = 16° somados ao foot-base de apoio (55) nas patas MO, BX (metade) e BO; satura em 1..3.
    // Vale a partir do próximo start().
    void set_apoio(int n) { apoio_ = n < 1 ? 1 : n > 3 ? 3 : n; }
    int  apoio() const { return apoio_; }
    void set_speed(int speed_0_100);
    int  speed() const { return speed_; }
    uint32_t step_timeouts() const { return timeouts_; }
    int  step_index() const { return step_; }
    int  step_count() const { return nsteps_; }

    // Monta a sequência de um movimento em `out` (até MAX_STEPS). Exposto para testes.
    // `apoio` (1..3) = nível da inclinação das mímicas (ver set_apoio).
    static int build(Motion m, Step* out, int apoio = 2);
    // Pose deitada (alvo de fold_pose/M_LIE) por motor: quadril hip0, joelho 90, tornozelo 45. O main a usa em
    // PwmBank::arm_dark para armar os servos já nessa pose (mesma tabela, sem duplicar números).
    static void lie_pose(float out[PwmBank::N]);

private:
    void issue_step(uint32_t now_ms);
    bool step_done(uint32_t now_ms);

    PwmBank* pwm_;
    Motion   motion_;
    Step     seq_[MAX_STEPS];
    int      nsteps_;
    int      step_;
    uint8_t  repeats_;
    uint32_t eta_ms_;
    uint32_t pause_until_ms_;
    bool     aborted_;
    bool     stop_step_;
    bool     asleep_;
    int      wake_leg_;
    uint32_t wake_last_ms_;
    bool     fault_;
    uint32_t timeouts_row_;
    Motion   last_gait_;
    Motion   last_completed_;
    int      speed_;
    int      speed_saved_;
    uint32_t timeouts_;
    int      apoio_;
};

}}  // namespace aracno::motor
