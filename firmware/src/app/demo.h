#pragma once
#include <stdint.h>
#include "aracno/types.h"
#include "motor/spider.h"

namespace aracno { namespace app {

// "Cérebro" mínimo da S03: só para exercitar laço, servos e segurança.
//   stand   → levanta (M_STAND) e fica parada
//   walk N  → levanta e anda N ciclos para frente, depois para
//   turn N  → levanta e gira N ciclos à esquerda
//   esticar → só leva as 18 juntas a 0° (M_ZERO, pulso 1,5 ms) e segura parada; para encaixar os braços (horn)
//   deitar  → leva a aranha à pose deitada (M_LIE: barriga no chão, joelhos 90°, tornozelos 45°), sem nunca erguer o corpo, e segura parada
// A política aprendida (S05) substitui esta classe; a interface é a mesma: next().
class Demo {
public:
    enum Mode { STAND, WALK, TURN, ESTICAR, DEITAR };
    Demo(Mode m, int cycles, uint8_t speed) : mode_(m), cycles_left_(cycles), speed_(speed), stood_(false), cycle_pending_(false) {}

    // Devolve o comando desejado dado o estado do stepper.
    Cmd next(const motor::Spider& sp) {
        Cmd c; c.action = STOP; c.speed = speed_;
        if (mode_ == ESTICAR) {
            // Só conta se o M_ZERO terminou todos os passos (abort/segurança não contam); depois, STOP para sempre.
            if (sp.last_completed() != motor::M_ZERO) c.action = ZERO_REQUEST;   // tratado pelo main: dispara M_ZERO
            return c;
        }
        if (mode_ == DEITAR) {
            // Só conta se o M_LIE terminou todos os passos (abort/segurança não contam); depois, STOP para sempre.
            if (sp.last_completed() != motor::M_LIE) c.action = LIE_REQUEST;   // tratado pelo main: dispara M_LIE
            return c;
        }
        if (!stood_) {
            // Só conta como "em pé" se o M_STAND terminou todos os passos (abort/segurança não contam).
            if (sp.last_completed() == motor::M_STAND) stood_ = true;
            c.action = STAND_REQUEST;   // tratado pelo main: dispara M_STAND
            if (stood_) c.action = STOP;
            return c;
        }
        // Um ciclo só conta quando o stepper realmente partiu (a segurança pode ter barrado).
        if (cycle_pending_ && sp.busy()) { --cycles_left_; cycle_pending_ = false; }
        if (cycles_left_ > 0 && !sp.busy()) {
            cycle_pending_ = true;
            c.action = (mode_ == WALK) ? FORWARD : (mode_ == TURN ? TURN_LEFT : STOP);
        } else if (sp.busy()) {
            c.action = (mode_ == WALK) ? FORWARD : (mode_ == TURN ? TURN_LEFT : STOP);
        }
        return c;
    }
    bool done(const motor::Spider& sp) const {
        if (mode_ == ESTICAR) return sp.last_completed() == motor::M_ZERO && !sp.busy();
        if (mode_ == DEITAR) return sp.last_completed() == motor::M_LIE && !sp.busy();
        return stood_ && cycles_left_ == 0 && !sp.busy();
    }
    bool stood() const { return stood_; }

    // Ação especial fora de aracno::Action, só do demo (não passa pela política).
    static const uint8_t STAND_REQUEST = 0xFE;
    static const uint8_t ZERO_REQUEST = 0xFD;   // idem, dispara M_ZERO (modo esticar)
    static const uint8_t LIE_REQUEST = 0xFC;    // idem, dispara M_LIE (modo deitar)

private:
    Mode mode_;
    int cycles_left_;
    uint8_t speed_;
    bool stood_;
    bool cycle_pending_;
};

}}  // namespace aracno::app
