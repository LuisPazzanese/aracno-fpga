#pragma once
#include <cstring>
#include <stdint.h>
#include "hal/lwbridge.h"
#include "hal/clock.h"

// Banco de registradores simulado compartilhado pelos testes de motor (pwm.cpp, mimica.cpp).
// Modelo do IP: 18 canais × 4 registradores; HIGH_DUR alvo vs. high_dur_temp que
// "chega" quando o teste chama settle(); STATUS = (alvo == temp).
struct FakeRegs : public aracno::hal::RegIo {
    uint32_t reg[18][4];
    mutable uint32_t temp[18];
    uint32_t writes;
    // Opcional (desligado por padrão): log de escritas em ordem, com instante, e "chegada" imediata do alvo.
    struct Write { uint64_t us; int ch; uint32_t idx, v; };
    static const int LOG_MAX = 2048;
    Write log[LOG_MAX];
    int nlog;
    bool logging;
    bool auto_settle;
    // Opcional: o alvo só "chega" (todos os canais) na leitura de STATUS de número `settle_after_reads` (1-based, soma dos canais);
    // INT_MAX = nunca chega. -1 = desligado (padrão: chega só com settle()/auto_settle). `status_reads` conta as leituras.
    int settle_after_reads;
    mutable int status_reads;
    FakeRegs() : writes(0), nlog(0), logging(false), auto_settle(false), settle_after_reads(-1), status_reads(0) { std::memset(reg, 0, sizeof reg); for (int i = 0; i < 18; ++i) temp[i] = 0; }
    static int ch(uint32_t base) { return static_cast<int>((0x110u - base) / 0x10u); }
    virtual void write32(uint32_t base, uint32_t idx, uint32_t v) {
        int c = ch(base);
        reg[c][idx] = v; ++writes;
        if (logging && nlog < LOG_MAX) { Write w = {aracno::hal::now_us(), c, idx, v}; log[nlog++] = w; }
        if (auto_settle && idx == 1) temp[c] = v;
    }
    virtual uint32_t read32(uint32_t base, uint32_t idx) const {
        int c = ch(base);
        if (idx == 2) {   // STATUS
            ++status_reads;
            if (settle_after_reads >= 0 && status_reads >= settle_after_reads) for (int i = 0; i < 18; ++i) temp[i] = reg[i][1];
            return reg[c][1] == temp[c] ? 1u : 0u;
        }
        return reg[c][idx];
    }
    void settle() { for (int i = 0; i < 18; ++i) temp[i] = reg[i][1]; }
    void settle(int c) { temp[c] = reg[c][1]; }
};
