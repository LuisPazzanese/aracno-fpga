#pragma once
#include <cstring>
#include <stdint.h>
#include "hal/lwbridge.h"

// Banco de registradores simulado compartilhado pelos testes de motor (pwm.cpp, mimica.cpp).
// Modelo do IP: 18 canais × 4 registradores; HIGH_DUR alvo vs. high_dur_temp que
// "chega" quando o teste chama settle(); STATUS = (alvo == temp).
struct FakeRegs : public aracno::hal::RegIo {
    uint32_t reg[18][4];
    uint32_t temp[18];
    uint32_t writes;
    FakeRegs() : writes(0) { std::memset(reg, 0, sizeof reg); for (int i = 0; i < 18; ++i) temp[i] = 0; }
    static int ch(uint32_t base) { return static_cast<int>((0x110u - base) / 0x10u); }
    virtual void write32(uint32_t base, uint32_t idx, uint32_t v) { reg[ch(base)][idx] = v; ++writes; }
    virtual uint32_t read32(uint32_t base, uint32_t idx) const {
        int c = ch(base);
        if (idx == 2) return reg[c][1] == temp[c] ? 1u : 0u;   // STATUS
        return reg[c][idx];
    }
    void settle() { for (int i = 0; i < 18; ++i) temp[i] = reg[i][1]; }
    void settle(int c) { temp[c] = reg[c][1]; }
};
