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
//   "oi" (acenar)            → M_WAVE (ByeBye da Terasic, 3 balanços num só start) e volta à pose em pé (M_LOWER_RF)
//   neutro / link perdido / pessoa fora do quadro → pata no chão
// costas=true (--costas, câmera atrás da aranha): espelho visto de trás, a pessoa vê a aranha de costas:
//   braço direito → pata da frente DIREITA (M_RAISE_RF; baixa com M_LOWER_RF) · braço esquerdo → pata ESQUERDA (M_RAISE_LF; baixa com M_LOWER_LF)
//   "oi" → M_WAVE_LF (o main escolhe o Motion; o código é o mesmo WAVE_REQUEST) e baixa com LOWER_L_REQUEST (a LF fica no ar)
// Só devolve STOP e os códigos especiais abaixo: nunca uma marcha. O main os trata como CROUCH para a segurança
// e dispara o Motion só com o stepper ocioso. Enquanto o stepper está ocupado devolve o código do movimento em
// curso (NUNCA STOP: stop_after_cycle() é inócuo com 1 ciclo, mas um STOP no meio do aceno confundiria a pose).
class Mimica {
public:
    enum Pose { POSE_STAND = 0, POSE_RAISED_L = 1, POSE_RAISED_R = 2 };

    // Códigos especiais fora de aracno::Action (0xFC-0xFE são do Demo).
    static const uint8_t RAISE_L_REQUEST = 0xFB;   // M_RAISE_LF ×1
    static const uint8_t RAISE_R_REQUEST = 0xFA;   // M_RAISE_RF ×1
    static const uint8_t WAVE_REQUEST = 0xF9;      // M_WAVE ×1 (M_WAVE_LF com --costas); os 3 balanços fazem parte do movimento
    static const uint8_t LOWER_REQUEST = 0xF8;     // M_LOWER_RF ×1 (descida gentil: baixa a RF e devolve o peso uma pata por vez)
    static const uint8_t LOWER_L_REQUEST = 0xF7;   // M_LOWER_LF ×1 (descida gentil espelhada; usado com a pata esquerda no ar)
    static const uint8_t STAND_REQUEST = Demo::STAND_REQUEST;   // 0xFE: levantar (M_STAND), igual ao do Demo

    static const int DEBOUNCE = 3;        // pacotes consecutivos iguais para mudar o alvo
    static const uint8_t MIN_CONF = 60;   // confiança mínima de um gesto ≠ neutro

    explicit Mimica(uint8_t speed, bool costas = false)
        : speed_(speed), costas_(costas), stood_(false), stand_seen_(false), target_(net::G_NEUTRO), cand_(net::G_NEUTRO), cand_n_(0), cand_seq_(0),
          wave_armed_(true), wave_pending_lower_(false), pending_left_(false), inflight_(motor::M_NONE), pose_(POSE_STAND) {}

    Cmd next(const motor::Spider& sp, const net::GesturePacket& g, bool linked) {
        Cmd c; c.action = STOP; c.speed = speed_;
        update_pose(sp);

        // 1. tombo/trava: reinicia o estado; o main faz o wake() escalonado. Depois, levanta de novo.
        if (sp.aborted()) {
            stood_ = false; stand_seen_ = false;
            target_ = net::G_NEUTRO; cand_n_ = 0;   // depois de um tombo, o gesto precisa ser visto de novo (3 pacotes novos)
            wave_pending_lower_ = false; pending_left_ = false; wave_armed_ = true; inflight_ = motor::M_NONE;
            return c;
        }
        if (!stood_) {
            if (sp.busy() && sp.current() == motor::M_STAND) stand_seen_ = true;
            else if (!sp.busy() && stand_seen_ && sp.last_completed() == motor::M_STAND) stood_ = true;
            if (!stood_) { c.action = STAND_REQUEST; return c; }
        }

        // 2. gesto estável (debounce por pacote novo)
        debounce(g, linked);
        if (target_ != net::G_OI) wave_armed_ = true;

        // 3. movimento em curso: repete o seu código (nunca STOP)
        if (sp.busy()) {
            motor::Motion cur = sp.current();
            if (cur == motor::M_RAISE_LF || cur == motor::M_RAISE_RF) inflight_ = cur;
            if ((cur == motor::M_WAVE || cur == motor::M_WAVE_LF) && !wave_pending_lower_) {
                wave_pending_lower_ = true; wave_armed_ = false;
                if (cur == motor::M_WAVE_LF) pending_left_ = true;   // a LF fica no ar: o LOWER certo é o espelhado
            }
            if (cur == motor::M_LOWER_RF || cur == motor::M_LOWER_LF) { wave_pending_lower_ = false; pending_left_ = false; }
            c.action = code_for(cur);
            return c;
        }
        // Levantar cortado pela segurança antes do fim: a pata pode estar no ar sem a pose derivada saber → baixa.
        if (inflight_ != motor::M_NONE) {
            if (sp.last_completed() != inflight_) { wave_pending_lower_ = true; pending_left_ = (inflight_ == motor::M_RAISE_LF); }
            inflight_ = motor::M_NONE;
        }

        // 4. pata pendente no ar (aceno terminado ou cortado): baixa ANTES de qualquer outro pedido, seja qual for o alvo
        //    (entre o fim do M_WAVE e o fim do M_LOWER_RF, ou do M_WAVE_LF e o fim do M_LOWER_LF, a pose() derivada já vale STAND com a RF (ou a LF, em costas) ainda no ar).
        if (wave_pending_lower_) { c.action = (pending_left_ || pose_ == POSE_RAISED_L) ? LOWER_L_REQUEST : LOWER_REQUEST; return c; }

        // 5. espelho
        Pose want = POSE_STAND;
        if (target_ == net::G_BRACO_DIR) want = costas_ ? POSE_RAISED_R : POSE_RAISED_L;
        else if (target_ == net::G_BRACO_ESQ) want = costas_ ? POSE_RAISED_L : POSE_RAISED_R;

        // 6. levantada na pose errada → baixa primeiro
        if (pose_ != POSE_STAND && want != pose_) { c.action = (pose_ == POSE_RAISED_L) ? LOWER_L_REQUEST : LOWER_REQUEST; return c; }
        // 7. em pé e o alvo é um braço → levanta a pata
        if (pose_ == POSE_STAND && want != POSE_STAND) { c.action = (want == POSE_RAISED_L) ? RAISE_L_REQUEST : RAISE_R_REQUEST; return c; }
        // 8. em pé e o alvo é "oi" → acena uma vez por gesto (re-arma quando o alvo deixa de ser "oi")
        if (pose_ == POSE_STAND && target_ == net::G_OI && wave_armed_ && !wave_pending_lower_) { c.action = WAVE_REQUEST; return c; }
        // 9.
        return c;
    }

    // Pose derivada de sp.last_completed() (M_RAISE_x → levantada; M_LOWER_RF/M_LOWER_LF/M_SLEEP_POSE/M_STAND → em pé; outro mantém).
    uint8_t pose() const { return static_cast<uint8_t>(pose_); }
    bool stood() const { return stood_; }
    uint8_t target() const { return target_; }

private:
    static uint8_t code_for(motor::Motion m) {
        switch (m) {
        case motor::M_STAND:      return STAND_REQUEST;
        case motor::M_RAISE_LF:   return RAISE_L_REQUEST;
        case motor::M_RAISE_RF:   return RAISE_R_REQUEST;
        case motor::M_WAVE:
        case motor::M_WAVE_LF:    return WAVE_REQUEST;
        case motor::M_LOWER_RF:   return LOWER_REQUEST;
        case motor::M_LOWER_LF:   return LOWER_L_REQUEST;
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
    bool stood_, stand_seen_;
    uint8_t target_, cand_;
    int cand_n_;
    uint32_t cand_seq_;
    bool wave_armed_, wave_pending_lower_, pending_left_;
    motor::Motion inflight_;
    Pose pose_;
};

}}  // namespace aracno::app
