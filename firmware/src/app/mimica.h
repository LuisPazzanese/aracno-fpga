#pragma once
#include <stdint.h>
#include "aracno/types.h"
#include "motor/spider.h"
#include "net/gesture_link.h"
#include "app/demo.h"

namespace aracno { namespace app {

// "Cérebro" da mímica (S13): a aranha copia, como num espelho, o gesto que o Pi vê.
//   braço direito da pessoa  → pata da frente ESQUERDA no ar (M_RAISE_LF)
//   braço esquerdo da pessoa → pata da frente DIREITA no ar (M_RAISE_RF)
//   "oi" com a mão DIREITA (G_OI)   → acena com a pata da frente ESQUERDA (M_WAVE_LF); com a mão ESQUERDA (G_OI_ESQ) → pata DIREITA (M_WAVE); volta à pose em pé com M_LOWER_*
//   neutro / link perdido / pessoa fora do quadro → pata no chão
// costas=true (--costas, câmera atrás da aranha): espelho visto de trás, a pessoa vê a aranha de costas:
//   braço direito → pata da frente DIREITA (M_RAISE_RF; baixa com M_LOWER_RF) · braço esquerdo → pata ESQUERDA (M_RAISE_LF; baixa com M_LOWER_LF)
//   "oi" → o lado do aceno também inverte: G_OI → M_WAVE (RF, WAVE_REQUEST), G_OI_ESQ → M_WAVE_LF (LF, WAVE_L_REQUEST); baixa a pata que ficou no ar
// Standby (sleep_after_ms > 0): começa DORMINDO (deitada, servos desligados; só o "oi" acorda); DORMINDO → ACORDANDO (levanta com o boot
// completo e já acena) → ATIVA (regras acima) → sem pessoa por sleep_after_ms → DEITANDO (M_LIE_DOWN, depois Spider::sleep()) → DORMINDO.
// Só devolve STOP e os códigos especiais abaixo: nunca uma marcha. O main os trata como CROUCH para a segurança
// e dispara o Motion só com o stepper ocioso. Enquanto o stepper está ocupado devolve o código do movimento em
// curso (NUNCA STOP: stop_after_cycle() é inócuo com 1 ciclo, mas um STOP no meio do aceno confundiria a pose).
class Mimica {
public:
    // Pose do AJS1: 0-2 vêm do último movimento concluído; 3-5 são o estado de standby.
    enum Pose { POSE_STAND = 0, POSE_RAISED_L = 1, POSE_RAISED_R = 2, POSE_SLEEPING = 3, POSE_WAKING = 4, POSE_LYING_DOWN = 5 };
    enum State { DORMINDO = 0, ACORDANDO, ATIVA, DEITANDO };

    // Códigos especiais fora de aracno::Action (0xFC-0xFE são do Demo).
    static const uint8_t RAISE_L_REQUEST = 0xFB;   // M_RAISE_LF ×1
    static const uint8_t RAISE_R_REQUEST = 0xFA;   // M_RAISE_RF ×1
    static const uint8_t WAVE_REQUEST = 0xF9;      // M_WAVE ×1 (pata da frente DIREITA); os 3 balanços fazem parte do movimento
    static const uint8_t WAVE_L_REQUEST = 0xF5;    // M_WAVE_LF ×1 (pata da frente ESQUERDA)
    static const uint8_t DANCE_REQUEST = 0xF4;     // M_DANCE ×1 (G_DANCA); termina com um aceno da pata esquerda (tchau)
    static const uint8_t LOWER_REQUEST = 0xF8;     // M_LOWER_RF ×1 (descida: baixa a RF, desfaz a inclinação e devolve a pata do meio)
    static const uint8_t LOWER_L_REQUEST = 0xF7;   // M_LOWER_LF ×1 (descida espelhada; usado com a pata esquerda no ar)
    static const uint8_t SLEEP_REQUEST = 0xF6;     // DEITANDO: o main dispara M_LIE_DOWN e, concluído, chama Spider::sleep()
    static const uint8_t STAND_REQUEST = Demo::STAND_REQUEST;   // 0xFE: levantar (M_STAND), igual ao do Demo

    static const int DEBOUNCE = 3;        // pacotes consecutivos iguais para mudar o alvo
    static const uint8_t MIN_CONF = 60;   // confiança mínima de um gesto ≠ neutro

    // sleep_after_ms: sem pessoa por este tempo → deita e desliga os servos; 0 = nunca dorme e começa em pé, como sempre (ATIVA).
    explicit Mimica(uint8_t speed, bool costas = false, uint32_t sleep_after_ms = 0)
        : speed_(speed), costas_(costas), sleep_after_ms_(sleep_after_ms), state_(sleep_after_ms ? DORMINDO : ATIVA),
          stood_(false), stand_seen_(false), target_(net::G_NEUTRO), cand_(net::G_NEUTRO), prev_target_(net::G_NEUTRO), cand_n_(0), cand_seq_(0),
          wave_armed_(true), wave_pending_lower_(false), pending_left_(false), wake_wave_(false), wake_left_(false), dance_armed_(true),
          after_dance_wave_(false), dance_seen_(false), idle_ms_(0), idle_seq_(0),
          have_time_(false), last_ms_(0), inflight_(motor::M_NONE), pose_(POSE_STAND) {}

    // now_ms: relógio do laço (ms); só serve ao contador de ausência (sleep_after_ms), então pode ficar 0 com sleep_after_ms = 0.
    Cmd next(const motor::Spider& sp, const net::GesturePacket& g, bool linked, uint32_t now_ms = 0) {
        Cmd c; c.action = STOP; c.speed = speed_;
        uint32_t dt = have_time_ ? now_ms - last_ms_ : 0;
        have_time_ = true; last_ms_ = now_ms;
        update_pose(sp);
        track_presence(g, linked, dt);

        // 1. tombo/trava: reinicia o estado; o main faz o wake() escalonado. Depois, levanta de novo (dormindo, continua dormindo).
        if (sp.aborted()) {
            stood_ = false; stand_seen_ = false;
            target_ = net::G_NEUTRO; cand_n_ = 0;   // depois de um tombo, o gesto precisa ser visto de novo (3 pacotes novos)
            wave_pending_lower_ = false; pending_left_ = false; wave_armed_ = true; inflight_ = motor::M_NONE; prev_target_ = net::G_NEUTRO;
            wake_wave_ = false; idle_ms_ = 0; after_dance_wave_ = false; dance_armed_ = true; dance_seen_ = false;
            if (sleep_after_ms_ && (state_ == ATIVA || state_ == DEITANDO)) state_ = ACORDANDO;
            return c;
        }

        // 1b. standby
        if (state_ == DORMINDO) {
            debounce(g, linked);   // o debounce segue rodando: o "oi" acorda; braços são ignorados
            if (!(linked && is_oi(target_))) return c;
            // O "oi" que acordou vira o aceno de boot (wake_wave_): o alvo continua "oi" e a regra 8 fica desarmada até o gesto mudar (depois do boot, 3 pacotes novos)
            state_ = ACORDANDO; wake_wave_ = true; wake_left_ = wave_left(target_); wave_armed_ = false; prev_target_ = target_;
            stood_ = false; stand_seen_ = false; idle_ms_ = 0;   // segue direto: levantar já neste ciclo
        }
        if (state_ == DEITANDO) {
            if (sp.asleep()) {   // M_LIE_DOWN concluído e servos desligados
                state_ = DORMINDO;
                target_ = net::G_NEUTRO; cand_ = net::G_NEUTRO; cand_n_ = 0;
                wave_pending_lower_ = false; pending_left_ = false; wave_armed_ = true; inflight_ = motor::M_NONE; prev_target_ = net::G_NEUTRO;
                wake_wave_ = false; stood_ = false; stand_seen_ = false; after_dance_wave_ = false; dance_armed_ = true; dance_seen_ = false;
                return c;
            }
            c.action = SLEEP_REQUEST;
            return c;
        }

        // 1c. o aceno do boot só vale se o link se mantém: link perdido durante o boot → cancela sem acenar
        if (wake_wave_ && !linked) wake_wave_ = false;
        if (after_dance_wave_ && !linked) after_dance_wave_ = false;   // link perdido durante a dança: termina a dança, sem tchau

        if (!stood_) {
            if (sp.busy() && sp.current() == motor::M_STAND) stand_seen_ = true;
            else if (!sp.busy() && stand_seen_ && sp.last_completed() == motor::M_STAND) stood_ = true;
            if (!stood_) { c.action = STAND_REQUEST; return c; }
            state_ = ATIVA;
        }

        // 2. gesto estável (debounce por pacote novo)
        debounce(g, linked);
        if (target_ != prev_target_) { prev_target_ = target_; wave_armed_ = true; dance_armed_ = true; }   // alvo mudou (inclusive oi ↔ oi_esq): acena/dança de novo

        // 3. movimento em curso: repete o seu código (nunca STOP)
        if (sp.busy()) {
            motor::Motion cur = sp.current();
            if (cur == motor::M_RAISE_LF || cur == motor::M_RAISE_RF) inflight_ = cur;
            if ((cur == motor::M_WAVE || cur == motor::M_WAVE_LF) && !wave_pending_lower_) {
                wave_pending_lower_ = true; wake_wave_ = false; after_dance_wave_ = false;
                // desarma só se o alvo atual é o "oi" que gerou ESTE aceno; se a mão já trocou (alvo do outro lado), o novo gesto continua armado
                wave_armed_ = !(is_oi(target_) && wave_left(target_) == (cur == motor::M_WAVE_LF));
                if (cur == motor::M_WAVE_LF) pending_left_ = true;   // a LF fica no ar: o LOWER certo é o espelhado
            }
            if (cur == motor::M_LOWER_RF || cur == motor::M_LOWER_LF) { wave_pending_lower_ = false; pending_left_ = false; }
            if (cur == motor::M_DANCE && !dance_seen_) {   // 1ª vez que vê a dança: tchau ao fim só com o link ok; desarma o gesto que a gerou (se ainda é o alvo)
                dance_seen_ = true; after_dance_wave_ = linked; dance_armed_ = (target_ != net::G_DANCA);
            }
            c.action = code_for(cur);
            return c;
        }
        dance_seen_ = false;   // parado: a próxima dança é "a 1ª vez" de novo
        // Levantar cortado pela segurança antes do fim: a pata pode estar no ar sem a pose derivada saber → baixa.
        if (inflight_ != motor::M_NONE) {
            if (sp.last_completed() != inflight_) { wave_pending_lower_ = true; pending_left_ = (inflight_ == motor::M_RAISE_LF); }
            inflight_ = motor::M_NONE;
        }

        // 4. pata pendente no ar (aceno terminado ou cortado): baixa ANTES de qualquer outro pedido, seja qual for o alvo
        //    (entre o fim do M_WAVE e o fim do M_LOWER_RF, ou do M_WAVE_LF e o fim do M_LOWER_LF, a pose() derivada já vale STAND com a RF (ou a LF, em costas) ainda no ar).
        if (wave_pending_lower_) { c.action = (pending_left_ || pose_ == POSE_RAISED_L) ? LOWER_L_REQUEST : LOWER_REQUEST; return c; }

        // 4b. aceno do boot: ela acordou com o "oi" e já responde, mesmo que o alvo já não seja "oi" (uma vez; limpo quando o WAVE começa)
        if (wake_wave_ && pose_ == POSE_STAND) { c.action = wake_left_ ? WAVE_L_REQUEST : WAVE_REQUEST; return c; }

        // 4c. tchau da dança (como a Terasic termina): só se a dança COMPLETOU e o link segue ok; cortada pela segurança → limpa sem acenar
        if (after_dance_wave_ && pose_ == POSE_STAND) {
            if (sp.last_completed() == motor::M_DANCE) { c.action = WAVE_L_REQUEST; return c; }
            after_dance_wave_ = false;
        }

        // 5. espelho
        Pose want = POSE_STAND;
        if (target_ == net::G_BRACO_DIR) want = costas_ ? POSE_RAISED_R : POSE_RAISED_L;
        else if (target_ == net::G_BRACO_ESQ) want = costas_ ? POSE_RAISED_L : POSE_RAISED_R;

        // 6. levantada na pose errada → baixa primeiro
        if (pose_ != POSE_STAND && want != pose_) { c.action = (pose_ == POSE_RAISED_L) ? LOWER_L_REQUEST : LOWER_REQUEST; return c; }
        // 7. em pé e o alvo é um braço → levanta a pata
        if (pose_ == POSE_STAND && want != POSE_STAND) { c.action = (want == POSE_RAISED_L) ? RAISE_L_REQUEST : RAISE_R_REQUEST; return c; }
        // 7b. em pé e o alvo é a dança → dança uma vez por gesto (re-arma quando o alvo muda; desarmada ao ver o M_DANCE começar)
        if (pose_ == POSE_STAND && target_ == net::G_DANCA && dance_armed_) { c.action = DANCE_REQUEST; return c; }
        // 8. em pé e o alvo é "oi" → acena uma vez por gesto (re-arma quando o alvo muda: neutro, outro gesto ou a outra mão)
        if (pose_ == POSE_STAND && is_oi(target_) && wave_armed_ && !wave_pending_lower_) { c.action = wave_left(target_) ? WAVE_L_REQUEST : WAVE_REQUEST; return c; }
        // 9. em pé, ocioso, sem pendência e sem pessoa há sleep_after_ms → deita (com a pata no ar, as regras 4/6 já baixaram: sem pessoa o alvo é neutro)
        if (sleep_after_ms_ && pose_ == POSE_STAND && idle_ms_ >= sleep_after_ms_) { state_ = DEITANDO; c.action = SLEEP_REQUEST; return c; }
        return c;
    }

    // Pose para o AJS1: em standby, 3 dormindo / 4 acordando / 5 deitando; senão a derivada de sp.last_completed()
    // (M_RAISE_x → levantada; M_LOWER_RF/M_LOWER_LF/M_SLEEP_POSE/M_STAND → em pé; outro mantém).
    uint8_t pose() const {
        if (state_ == DORMINDO) return POSE_SLEEPING;
        if (state_ == ACORDANDO) return POSE_WAKING;
        if (state_ == DEITANDO) return POSE_LYING_DOWN;
        return static_cast<uint8_t>(pose_);
    }
    bool stood() const { return stood_; }
    uint8_t target() const { return target_; }
    State state() const { return state_; }
    // Há um aceno de boot pendente (acordou com o "oi"); para o log do main.
    bool wake_wave() const { return wake_wave_; }
    // Tempo sem pessoa (ms), com granularidade do laço; para o log do main.
    uint32_t idle_ms() const { return idle_ms_; }

private:
    static bool is_oi(uint8_t t) { return t == net::G_OI || t == net::G_OI_ESQ; }
    // Espelho: G_OI (mão direita da pessoa) acena com a pata ESQUERDA; G_OI_ESQ com a DIREITA; --costas inverte os dois.
    bool wave_left(uint8_t t) const { return (t == net::G_OI) != costas_; }

    static uint8_t code_for(motor::Motion m) {
        switch (m) {
        case motor::M_STAND:      return STAND_REQUEST;
        case motor::M_RAISE_LF:   return RAISE_L_REQUEST;
        case motor::M_RAISE_RF:   return RAISE_R_REQUEST;
        case motor::M_WAVE:       return WAVE_REQUEST;
        case motor::M_WAVE_LF:    return WAVE_L_REQUEST;
        case motor::M_DANCE:      return DANCE_REQUEST;
        case motor::M_LOWER_RF:   return LOWER_REQUEST;
        case motor::M_LOWER_LF:   return LOWER_L_REQUEST;
        case motor::M_LIE_DOWN:   return SLEEP_REQUEST;
        default:                  return STOP;
        }
    }

    void update_pose(const motor::Spider& sp) {
        switch (sp.last_completed()) {
        case motor::M_RAISE_LF:   pose_ = POSE_RAISED_L; break;
        case motor::M_RAISE_RF:   pose_ = POSE_RAISED_R; break;
        case motor::M_LOWER_RF:
        case motor::M_LOWER_LF:
        case motor::M_SLEEP_POSE:
        case motor::M_STAND:      pose_ = POSE_STAND; break;
        default: break;
        }
    }

    // Contador de ausência: zera a cada pacote NOVO com pessoa (flags bit0) e link ok; senão cresce com o tempo do laço.
    void track_presence(const net::GesturePacket& g, bool linked, uint32_t dt) {
        bool fresh = g.seq != idle_seq_;
        idle_seq_ = g.seq;
        if (fresh && linked && (g.flags & 1u)) idle_ms_ = 0;
        else if (idle_ms_ < 0xFFFFFFFFu - dt) idle_ms_ += dt;
    }

    void debounce(const net::GesturePacket& g, bool linked) {
        if (!linked) {   // link perdido: pata no chão na hora; o pacote velho não conta quando o link voltar
            target_ = net::G_NEUTRO; cand_ = net::G_NEUTRO; cand_n_ = 0; cand_seq_ = g.seq;
            return;
        }
        if (g.seq == cand_seq_) return;   // o mesmo pacote visto em outro ciclo do laço
        cand_seq_ = g.seq;
        uint8_t eff = (g.flags & 1u) ? g.gesture : static_cast<uint8_t>(net::G_NEUTRO);
        if (eff != net::G_NEUTRO && g.conf < MIN_CONF) { cand_n_ = 0; return; }   // gesto fraco: quebra a sequência
        if (cand_n_ > 0 && eff == cand_) { if (cand_n_ < DEBOUNCE) ++cand_n_; }
        else { cand_ = eff; cand_n_ = 1; }
        if (cand_n_ >= DEBOUNCE) target_ = cand_;
    }

    uint8_t speed_;
    bool costas_;
    uint32_t sleep_after_ms_;
    State state_;
    bool stood_, stand_seen_;
    uint8_t target_, cand_, prev_target_;
    int cand_n_;
    uint32_t cand_seq_;
    bool wave_armed_, wave_pending_lower_, pending_left_, wake_wave_, wake_left_, dance_armed_, after_dance_wave_, dance_seen_;
    uint32_t idle_ms_, idle_seq_;
    bool have_time_;
    uint32_t last_ms_;
    motor::Motion inflight_;
    Pose pose_;
};

}}  // namespace aracno::app
