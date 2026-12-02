#include "motor/spider.h"

namespace aracno { namespace motor {

// Constantes de CSpider.cpp (Spider CD), em graus.
static const int8_t KNEE_UP   = 60;   // Knee_Up_Base
static const int8_t KNEE_DOWN = 45;   // Knee_Down_Base
static const int8_t HIP_F     = -20;  // HipF_Base
static const int8_t HIP_M     = 0;    // HipM_Base
static const int8_t HIP_B     = 20;   // HipB_Base
static const int8_t ANKLE     = 45;   // Ankle_Base
static const int8_t DANCE     = 20;   // Dance_Angle
static const int8_t CROUCH_FOOT = 65; // [A AJUSTAR NO LAB]: SetFootY(45)=em pé, 90=no chão

enum { RF = 0, RM, RB, LF, LM, LB };
enum { HIP = 0, KNEE, ANKLE_J };
static inline uint8_t mot(int leg, int joint) { return static_cast<uint8_t>(leg * 3 + joint); }

namespace {

struct Builder {
    Step* out;
    int n;
    int d;   // transferência de peso (Spider::set_apoio 1..3): 0, 10, 20 (ver shift_weight)
    Builder(Step* o, int apoio) : out(o), n(0), d((apoio - 1) * 10) {}
    Step& cur() { return out[n - 1]; }
    void begin(uint16_t pause = 0) {
        if (n >= Spider::MAX_STEPS) return;
        out[n].n = 0;
        out[n].pause_ms = pause;
        ++n;
    }
    void set(int leg, int joint, int deg) {
        Step& s = cur();
        if (s.n >= 18) return;
        s.a[s.n].motor = mot(leg, joint);
        s.a[s.n].deg = static_cast<int8_t>(deg);
        ++s.n;
    }
    // CSpider::MoveTripod(tripod, joint, F, M, B): tripé 0 = RF,LM,RB; tripé 1 = LF,RM,LB.
    void tripod(int t, int joint, int f, int m, int b) {
        if (t == 0) { set(RF, joint, f); set(LM, joint, m); set(RB, joint, b); }
        else        { set(LF, joint, f); set(RM, joint, m); set(LB, joint, b); }
    }
    // CSpider::SetFootY(leg, a): joelho e tornozelo = a.
    void foot(int leg, int a) { set(leg, ANKLE_J, a); set(leg, KNEE, a); }
    void foot_all(int a) { for (int l = 0; l < 6; ++l) foot(l, a); }
};

// CSpider::MoveForward (6 passos por ciclo); backward inverte os sinais dos quadris.
void gait_cycle(Builder& b, int dir) {
    b.begin(); b.tripod(0, KNEE, KNEE_UP, KNEE_UP, KNEE_UP);
    b.begin(); b.tripod(0, HIP, HIP_F + 20 * dir, HIP_M + 20 * dir, HIP_B + 20 * dir);
               b.tripod(1, HIP, HIP_F - 20 * dir, HIP_M - 20 * dir, HIP_B - 20 * dir);
    b.begin(); b.tripod(0, KNEE, KNEE_DOWN, KNEE_DOWN, KNEE_DOWN);
    b.begin(); b.tripod(1, KNEE, KNEE_UP, KNEE_UP, KNEE_UP);
    b.begin(); b.tripod(0, HIP, HIP_F - 20 * dir, HIP_M - 20 * dir, HIP_B - 20 * dir);
               b.tripod(1, HIP, HIP_F + 20 * dir, HIP_M + 20 * dir, HIP_B + 20 * dir);
    b.begin(); b.tripod(1, KNEE, KNEE_DOWN, KNEE_DOWN, KNEE_DOWN);
}

// CSpider::RotatelRight (s=-1) / RotatelLeft (s=+1).
void rotate_cycle(Builder& b, int s) {
    b.begin(); b.tripod(0, KNEE, KNEE_UP, KNEE_UP, KNEE_UP);
    b.begin(); b.tripod(0, HIP, HIP_F + 30 * s, HIP_M - 30 * s, HIP_B + 30 * s);
    b.begin(); b.tripod(0, KNEE, KNEE_DOWN, KNEE_DOWN, KNEE_DOWN);
    b.begin(); b.tripod(1, KNEE, KNEE_UP, KNEE_UP, KNEE_UP);
    b.begin(); b.tripod(0, HIP, HIP_F, HIP_M, HIP_B);
    b.begin(); b.tripod(1, KNEE, KNEE_DOWN, KNEE_DOWN, KNEE_DOWN);
}

// CSpider::TiltForward/Backward/Left/Right/None.
void tilt(Builder& b, Motion m) {
    b.begin();
    switch (m) {
    case M_TILT_F:
        b.foot(LF, KNEE_DOWN + DANCE); b.foot(LM, KNEE_DOWN); b.foot(LB, KNEE_DOWN - DANCE);
        b.foot(RF, KNEE_DOWN + DANCE); b.foot(RM, KNEE_DOWN); b.foot(RB, KNEE_DOWN - DANCE);
        break;
    case M_TILT_B:
        b.foot(LF, KNEE_DOWN - DANCE); b.foot(LM, KNEE_DOWN); b.foot(LB, KNEE_DOWN + DANCE);
        b.foot(RF, KNEE_DOWN - DANCE); b.foot(RM, KNEE_DOWN); b.foot(RB, KNEE_DOWN + DANCE);
        break;
    case M_TILT_L:
        b.foot(LF, KNEE_DOWN + DANCE); b.foot(LM, KNEE_DOWN + DANCE); b.foot(LB, KNEE_DOWN + DANCE);
        b.foot(RF, KNEE_DOWN - DANCE); b.foot(RM, KNEE_DOWN - DANCE); b.foot(RB, KNEE_DOWN - DANCE);
        break;
    case M_TILT_R:
        b.foot(LF, KNEE_DOWN - DANCE); b.foot(LM, KNEE_DOWN - DANCE); b.foot(LB, KNEE_DOWN - DANCE);
        b.foot(RF, KNEE_DOWN + DANCE); b.foot(RM, KNEE_DOWN + DANCE); b.foot(RB, KNEE_DOWN + DANCE);
        break;
    default:
        b.foot_all(KNEE_DOWN);
        break;
    }
}

// Quadris na base de cada perna (RF, RM, RB, LF, LM, LB).
static const int8_t hip0[6] = {HIP_F, HIP_M, HIP_B, HIP_F, HIP_M, HIP_B};

// CSpider::Init (CSpider.cpp): cada junta de cada perna vai a 0°, uma por vez, com 100 ms de pausa
// (ordem junta-major: 6 quadris, 6 joelhos, 6 tornozelos). Só M_ZERO usa os 0° (encaixe dos braços/horn).
void init_pose(Builder& b) {
    for (int joint = 0; joint < 3; ++joint)
        for (int leg = 0; leg < 6; ++leg) { b.begin(100); b.set(leg, joint, 0); }
}

// Pose deitada (barriga no chão): quadril na base (hip0), joelho 90, tornozelo 45 (o estado a que o Standup de CSpider.cpp parte).
int lie_deg(int leg, int joint) { return joint == HIP ? hip0[leg] : joint == KNEE ? 90 : ANKLE; }

// Desvio da Terasic: o Init a 0° deixa as 6 patas esticadas na horizontal e a aranha escorrega/cai da mesa.
// Aqui cada junta vai, em vez disso, direto à pose deitada (lie_deg). Mantém a sequência do Init: UMA junta por passo,
// 100 ms de pausa, junta-major; mover os servos todos juntos já derrubou a fonte (SMK) pela corrente de partida.
// Os servos começam soltos (ABORT=1, ver PwmBank::arm_dark) já com high_dur_temp na pose deitada: Spider::issue_step
// religa cada um (ABORT=0) no seu passo, e ele vai do solto direto à pose, sem passar por 0°.
void fold_pose(Builder& b) {
    for (int joint = 0; joint < 3; ++joint)
        for (int leg = 0; leg < 6; ++leg) { b.begin(100); b.set(leg, joint, lie_deg(leg, joint)); }
}

// CSpider::Reset: pares de pernas (i, 5-i): joelho 60 + quadril base + tornozelo 45; depois joelho 45.
// (M_SLEEP_POSE; usado pela marcha e pelos demos. A mímica baixa com lower_front, não com o Reset.)
void reset_pose(Builder& b) {
    for (int k = 0; k < 3; ++k) {
        int i = k, j = 5 - k;
        b.begin();
        b.set(i, KNEE, KNEE_UP); b.set(j, KNEE, KNEE_UP);
        b.set(i, HIP, hip0[i]);  b.set(j, HIP, hip0[j]);
        b.set(i, ANKLE_J, ANKLE); b.set(j, ANKLE_J, ANKLE);
        b.begin();
        b.set(i, KNEE, KNEE_DOWN); b.set(j, KNEE, KNEE_DOWN);
    }
}

// Teste de cada pata já em pé (sem equivalente na Terasic): uma por vez, na ordem RF, RM, RB, LF, LM, LB, o joelho sobe a
// KNEE_UP e volta a KNEE_DOWN (os mesmos 60/45 do Reset e da marcha) com as outras 5 no chão; 6 patas × 2 passos = 12 passos.
void leg_check(Builder& b) {
    for (int leg = 0; leg < 6; ++leg) {
        b.begin(); b.set(leg, KNEE, KNEE_UP);
        b.begin(); b.set(leg, KNEE, KNEE_DOWN);
    }
}

// Pernas relativas à pata da frente X que sobe (RF ou LF): O = a outra da frente; M = do meio, B = de trás; ...X do lado de X, ...O do outro.
struct Side { int x, mx, bx, o, mo, bo; };
Side side_of(int x) {
    int ob = (x == RF) ? LF : RF;
    Side s = {x, x + 1, x + 2, ob, ob + 1, ob + 2};
    return s;
}

// Uma pata de apoio é reposicionada sem arrastar e pousa NO PLANO das outras (foot = KNEE_DOWN = ANKLE): 3 passos de 150 ms
// (corrente assenta), cada um mexendo numa junta só — (a) joelho a KNEE_UP com o quadril parado, (b) quadril no alvo com o pé
// fora do chão, (c) joelho KNEE_DOWN com tornozelo ANKLE. As outras 5 apoiam todo o tempo e têm o mesmo foot.
void shift_leg(Builder& b, int leg, int hip) {
    b.begin(150); b.set(leg, KNEE, KNEE_UP);
    b.begin(150); b.set(leg, HIP, hip);
    b.begin(150); b.set(leg, ANKLE_J, ANKLE); b.set(leg, KNEE, KNEE_DOWN);
}

// Inclinação do corpo com as 6 patas no chão (como o Tilt de CSpider e o passo 2 do ByeBye): foot das de trás e das do meio/O.
void tilt_shift(Builder& b, const Side& s, int back_foot, int mid_foot) {
    b.begin(150);
    b.foot(s.bx, back_foot); b.foot(s.bo, back_foot);
    b.foot(s.mx, mid_foot);  b.foot(s.mo, mid_foot);  b.foot(s.o, mid_foot);
}

// Transferência de peso ANTES de tirar a pata da frente X do chão (a Terasic, em CSpider::ByeBye passos 1-2, move 4 patas / 8 servos de
// uma vez; aqui é UMA pata por vez, na ordem BX, BO, MX, MO, O). Em três fases, 18 passos:
//   1. reposicionar os quadris (shift_leg, 15 passos), sempre pousando em foot 45, no plano das outras patas:
//        BX, BO (trás): quadril HIP_B − 20 (pés de trás para baixo do corpo, como a Terasic);
//        MX, MO (meio): quadril HIP_M + 20 (Terasic);
//        O (outra da frente): quadril HIP_F − d/2 (um pouco à frente, alarga o apoio).
//   2. com as 6 no chão, inclinar em 2 incrementos (metade e total, 150 ms; tilt_shift): foot das de trás = KNEE_DOWN + DANCE + d
//      (Terasic 65; foot maior = pé mais alto em relação ao corpo = traseira mais baixa), foot do meio e da O = KNEE_DOWN + d/2.
// Antes de tudo, um passo que re-nivela as 5 de apoio em foot(KNEE_DOWN) nos quadris atuais (sem efeito a partir da pose em pé; fecha o caso de um
// M_LOWER_* cortado antes do seu re-nivelamento e um novo RAISE partindo de foot 65+d: as patas só sobem de foot 45). 18 passos no total.
// d = 0/10/20 (Spider::set_apoio 1..3). Nível 1 = ângulos da Terasic, mas em sequência.
// Convenções (conferidas em hip0, no Tilt e no CROUCH_FOOT): quadril negativo = para a frente, positivo = para trás [INFERÊNCIA pelas bases
// F −20, M 0, B +20]; joelho/foot 45 = em pé, maior = corpo mais baixo (90 = barriga no chão); KNEE_UP (60) com o tornozelo a 45 tira o pé do chão.
void shift_weight(Builder& b, int x) {
    const Side s = side_of(x);
    const int d = b.d;
    tilt_shift(b, s, KNEE_DOWN, KNEE_DOWN);   // re-nivela
    shift_leg(b, s.bx, HIP_B - 20);
    shift_leg(b, s.bo, HIP_B - 20);
    shift_leg(b, s.mx, HIP_M + 20);
    shift_leg(b, s.mo, HIP_M + 20);
    shift_leg(b, s.o,  HIP_F - d / 2);
    const int back = DANCE + d, mid = d / 2;   // deslocamento total do foot em relação a KNEE_DOWN
    tilt_shift(b, s, KNEE_DOWN + back / 2, KNEE_DOWN + mid / 2);
    tilt_shift(b, s, KNEE_DOWN + back,     KNEE_DOWN + mid);
}

// CSpider::ByeBye passos 3-4: joelho a 60 e tornozelo a -45 (Ankle_Base - 90) da pata da frente; devagar (200 ms por passo).
void raise_front(Builder& b, int leg) {
    b.begin(200); b.set(leg, KNEE, KNEE_UP);
    b.begin(200); b.set(leg, ANKLE_J, ANKLE - 90);
}

// CSpider::ByeBye passos 5-6, 3 vezes: quadril de X a HIP_F + 20 (0°) e de volta a HIP_F (−20); amplitude 20° (a Terasic usa +10/−30).
void wave_swings(Builder& b, int leg) {
    for (int k = 0; k < 3; ++k) {
        b.begin(); b.set(leg, HIP, HIP_F + 20);
        b.begin(); b.set(leg, HIP, HIP_F);
    }
}

// Descida gentil (sem equivalente na Terasic; o Reset move 2 patas por vez e foi onde a SMK cortou), 18 passos:
//   1. a pata X desce no lugar, uma junta por vez: quadril na base (ainda no ar; no-op depois de M_WAVE, que termina em HIP_F, mas
//      necessário se o aceno foi cortado), depois tornozelo ANKLE e joelho KNEE_DOWN;
//   2. um passo que devolve as 5 de apoio a foot(KNEE_DOWN) nos quadris atuais (re-nivela: 6 no chão, como o M_TILT_N). Sem ele o
//      "KNEE_UP" de uma pata de trás (65+d → 60) estenderia a perna em vez de erguê-la;
//   3. cada apoio, um por vez (O, MO, MX, BO, BX): joelho KNEE_UP, quadril na base com o pé fora do chão, joelho KNEE_DOWN + ANKLE.
// Fim = pose em pé do reset_pose nas 18 juntas.
void lower_front(Builder& b, int x) {
    const Side s = side_of(x);
    b.begin(200); b.set(x, HIP, hip0[x]);
    b.begin(200); b.set(x, ANKLE_J, ANKLE); b.set(x, KNEE, KNEE_DOWN);
    const int order[5] = {s.o, s.mo, s.mx, s.bo, s.bx};
    b.begin(150);
    for (int i = 0; i < 5; ++i) b.foot(order[i], KNEE_DOWN);
    for (int i = 0; i < 5; ++i) {
        int leg = order[i];
        b.begin(150); b.set(leg, KNEE, KNEE_UP);
        b.begin(150); b.set(leg, HIP, hip0[leg]);
        b.begin(150); b.set(leg, ANKLE_J, ANKLE); b.set(leg, KNEE, KNEE_DOWN);
    }
}

}  // namespace

void Spider::lie_pose(float out[PwmBank::N]) {
    for (int leg = 0; leg < 6; ++leg)
        for (int joint = 0; joint < 3; ++joint) out[mot(leg, joint)] = static_cast<float>(lie_deg(leg, joint));
}

int Spider::build(Motion m, Step* out, int apoio) {
    if (apoio < 1) apoio = 1;
    if (apoio > 3) apoio = 3;
    Builder b(out, apoio);
    switch (m) {
    case M_STAND: {
        // Deriva do Init + Standup + Reset de CSpider.cpp, com o Init a 0° trocado por dobrar até a pose deitada (ver fold_pose):
        //  1. fold_pose: 18 passos, uma junta por passo (limita a corrente de partida);
        //  2. CSpider::Standup: joelhos 90→45 em passos de 5°, tornozelo 45. O passo que só punha os quadris na base saiu:
        //     fold_pose já os deixou lá (hip0);
        //  3. CSpider::Reset: 6 passos;
        //  4. leg_check: 12 passos (já em pé, antes de qualquer gesto da Mímica, que só atende após o M_STAND concluir).
        // Total 18 + 10 + 6 + 12 = 46 passos ≤ MAX_STEPS (48).
        fold_pose(b);
        for (int k = 90; k >= 45; k -= 5) {
            b.begin();
            for (int leg = 0; leg < 6; ++leg) { b.set(leg, KNEE, k); b.set(leg, ANKLE_J, ANKLE); }
        }
        reset_pose(b);
        leg_check(b);
        break;
    }
    case M_ZERO:
        init_pose(b); break;   // CSpider::Init fiel (18 juntas a 0°): serve para encaixar os braços dos servos
    case M_LIE:
        // Pose deitada: barriga no chão, joelho 90, tornozelo 45; nunca ergue. Mesmos 18 passos do fold_pose.
        fold_pose(b);
        break;
    case M_FORWARD:  gait_cycle(b, +1); break;
    case M_BACKWARD: gait_cycle(b, -1); break;
    case M_ROTATE_L: rotate_cycle(b, +1); break;
    case M_ROTATE_R: rotate_cycle(b, -1); break;
    case M_TILT_F: case M_TILT_B: case M_TILT_L: case M_TILT_R: case M_TILT_N:
        tilt(b, m); break;
    case M_CROUCH:
        b.begin(); b.foot_all(CROUCH_FOOT); break;
    case M_LUNGE:
        tilt(b, M_TILT_F);
        gait_cycle(b, +1);
        tilt(b, M_TILT_N);
        break;
    case M_SLEEP_POSE:
        reset_pose(b); break;
    case M_LOWER_LF: lower_front(b, LF); break;
    case M_LOWER_RF: lower_front(b, RF); break;
    case M_RAISE_RF: shift_weight(b, RF); raise_front(b, RF); break;
    case M_RAISE_LF: shift_weight(b, LF); raise_front(b, LF); break;
    case M_WAVE:
        // ByeBye completo num único start: transferência de peso, levanta a RF e 3 balanços de quadril (0° ↔ −20°).
        shift_weight(b, RF); raise_front(b, RF); wave_swings(b, RF);
        break;
    case M_WAVE_LF:
        // ByeBye espelhado: mesmos graus do M_WAVE (RF → LF). Convenção de sinal: o Builder escreve o mesmo ângulo nos dois lados
        // (hip0, gait_cycle, BodyForward em CSpider.cpp:357-360) porque CMotor::Move nega só os motores 0-8 (RF/RM/RB), CMotor.cpp:132-135
        // (pwm.cpp:58,65 `motor < 9`); logo o mesmo ângulo na LF é a imagem espelhada do da RF (frente e trás simétricos).
        // [INFERÊNCIA] confirmar no lab que a LF vai à frente e atrás como a RF (não há ByeBye da Terasic com a LF).
        shift_weight(b, LF); raise_front(b, LF); wave_swings(b, LF);
        break;
    default:
        break;
    }
    return b.n;
}

Spider::Spider()
    : pwm_(0), motion_(M_NONE), nsteps_(0), step_(0), repeats_(0), eta_ms_(0),
      pause_until_ms_(0), aborted_(false), stop_step_(false), wake_leg_(6), wake_last_ms_(0),
      fault_(false), timeouts_row_(0), last_gait_(M_NONE), last_completed_(M_NONE), speed_(50), speed_saved_(50), timeouts_(0), apoio_(2) {}

bool Spider::start(Motion m, uint8_t repeats, uint32_t now_ms) {
    if (motion_ != M_NONE || !pwm_ || m == M_NONE || m >= N_MOTIONS) return false;
    if (aborted_ || fault_) return false;   // religar primeiro (wake), de forma escalonada
    int n0 = 0;
    // CSpider::RotatelLeft/Right chamam Reset() se os quadris não estão na base (após marcha).
    if ((m == M_ROTATE_L || m == M_ROTATE_R) &&
        (last_gait_ == M_FORWARD || last_gait_ == M_BACKWARD || last_gait_ == M_LUNGE))
        n0 = build(M_SLEEP_POSE, seq_, apoio_);
    int n1 = build(m, seq_ + n0, apoio_);
    if (n1 == 0 || n0 + n1 > MAX_STEPS) return false;
    nsteps_ = n0 + n1;
    motion_ = m;
    repeats_ = repeats ? repeats : 1;
    step_ = 0;
    stop_step_ = false;
    if (m == M_FORWARD || m == M_BACKWARD || m == M_LUNGE || m == M_ROTATE_L || m == M_ROTATE_R) last_gait_ = m;
    if (m == M_LUNGE) { speed_saved_ = speed_; set_speed(100); }
    issue_step(now_ms);
    return true;
}

void Spider::issue_step(uint32_t now_ms) {
    const Step& s = seq_[step_];
    eta_ms_ = now_ms;
    for (uint8_t i = 0; i < s.n; ++i) {
        // Servo ainda solto (ABORT=1 desde PwmBank::init): religa só o que este passo move. Depois de abort_now() + wake()
        // todos já estão religados (high_dur_temp seguiu a rampa solta, então voltam à última posição comandada, como antes);
        // o M_STAND seguinte então só os move um por vez, sem nova liberação.
        if (pwm_->aborted(s.a[i].motor)) pwm_->abort(s.a[i].motor, false);
        pwm_->move(s.a[i].motor, static_cast<float>(s.a[i].deg), now_ms);
        uint32_t e = pwm_->eta_ms(s.a[i].motor);
        if (e > eta_ms_) eta_ms_ = e;
    }
    pause_until_ms_ = 0;
}

bool Spider::step_done(uint32_t now_ms) {
    const Step& s = seq_[step_];
    bool all = true;
    for (uint8_t i = 0; i < s.n && all; ++i)
        if (!pwm_->ready(s.a[i].motor)) all = false;
    if (!all) {
        // Timeout: rampa estimada + 100 ms. Conta como anomalia (servo preso, FPGA fora).
        if (now_ms >= eta_ms_ + 100u) { ++timeouts_; ++timeouts_row_; return true; }
        return false;
    }
    timeouts_row_ = 0;
    return true;
}

void Spider::tick(uint32_t now_ms) {
    // Reativação escalonada: 3 servos (uma perna) a cada 100 ms, como CSpider::WakeUp.
    if (wake_leg_ < 6) {
        if (now_ms - wake_last_ms_ >= 100u || wake_last_ms_ == 0) {
            for (int j = 0; j < 3; ++j) pwm_->abort(wake_leg_ * 3 + j, false);
            wake_last_ms_ = now_ms;
            ++wake_leg_;
            if (wake_leg_ == 6) { aborted_ = false; fault_ = false; timeouts_row_ = 0; }
        }
        return;
    }
    if (motion_ == M_NONE) return;
    if (pause_until_ms_) {
        if (now_ms < pause_until_ms_) return;
        pause_until_ms_ = 0;
    } else {
        if (!step_done(now_ms)) return;
        if (timeouts_row_ >= FAULT_TIMEOUTS) {
            // FPGA fora ou servo preso: não insistir. Fica em falha até wake().
            fault_ = true;
            if (motion_ == M_LUNGE) set_speed(speed_saved_);
            motion_ = M_NONE;
            return;
        }
        if (seq_[step_].pause_ms) {
            pause_until_ms_ = now_ms + seq_[step_].pause_ms;
            return;
        }
    }
    ++step_;
    if (stop_step_ || step_ >= nsteps_) {
        if (!stop_step_ && repeats_ > 1) { --repeats_; step_ = 0; }
        else {
            if (motion_ == M_LUNGE) set_speed(speed_saved_);
            if (!stop_step_) last_completed_ = motion_;
            motion_ = M_NONE;
            stop_step_ = false;
            return;
        }
    }
    issue_step(now_ms);
}

void Spider::abort_now() {
    if (pwm_) pwm_->abort_all(true);
    aborted_ = true;
    wake_leg_ = 6;             // cancela reativação em curso
    if (motion_ == M_LUNGE) set_speed(speed_saved_);
    motion_ = M_NONE;
    stop_step_ = false;
}

void Spider::wake() {
    if (!pwm_ || !aborted_ || wake_leg_ < 6) return;   // já religado ou já religando
    wake_leg_ = 0;
    wake_last_ms_ = 0;
}

void Spider::set_speed(int speed) {
    // CSpider::SetSpeed satura em [10, 100].
    if (speed > 100) speed = 100;
    if (speed < 10) speed = 10;
    speed_ = speed;
    if (pwm_) pwm_->set_speed_all(speed);
}

}}  // namespace aracno::motor
