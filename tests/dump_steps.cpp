// Despeja em JSON as tabelas de passos de Spider::build() para todos os Motion e apoio 1..3.
// Não é um teste: o Makefile o exclui de `make test` e o roda em `make dump-steps` (→ tests/build/steps.json).
// Consumido por tools/equilibrio.py (simulador estático de equilíbrio). Só usa a API pública (Spider::build,
// Step::n, Step::a[], Step::pause_ms); campos novos do Step são ignorados.
//   {"motions":[{"name":"M_RAISE_RF","apoio":2,"steps":[{"pause_ms":150,"set":[[motor,deg],...]},...]},...]}
#include <stdio.h>
#include "motor/spider.h"

using namespace aracno::motor;

// Mesma ordem do enum Motion (spider.h). Se o enum mudar, o static_assert abaixo falha: atualize aqui.
static const char* const NOMES[] = {
    "M_NONE", "M_STAND", "M_FORWARD", "M_BACKWARD", "M_ROTATE_L", "M_ROTATE_R",
    "M_TILT_F", "M_TILT_B", "M_TILT_L", "M_TILT_R", "M_TILT_N",
    "M_CROUCH", "M_LUNGE", "M_SLEEP_POSE", "M_ZERO", "M_LIE",
    "M_RAISE_RF", "M_RAISE_LF", "M_WAVE", "M_LOWER_LF", "M_WAVE_LF", "M_LOWER_RF",
    "M_LIE_DOWN",
};
static_assert(sizeof(NOMES) / sizeof(NOMES[0]) == N_MOTIONS,
              "NOMES[] fora de sincronia com enum Motion (spider.h): atualize tests/dump_steps.cpp");
static_assert(M_NONE == 0 && M_STAND == 1 && M_LIE == 15 && M_RAISE_RF == 16 && M_LOWER_RF == 21 && M_LIE_DOWN == 22,
              "ordem do enum Motion mudou: confira NOMES[] em tests/dump_steps.cpp");

int main() {
    static Step buf[Spider::MAX_STEPS];
    printf("{\"motions\":[");
    bool first = true;
    for (int m = 0; m < N_MOTIONS; ++m) {
        for (int apoio = 1; apoio <= 3; ++apoio) {
            int n = Spider::build(static_cast<Motion>(m), buf, apoio);
            printf("%s\n{\"name\":\"%s\",\"apoio\":%d,\"steps\":[", first ? "" : ",", NOMES[m], apoio);
            first = false;
            for (int i = 0; i < n; ++i) {
                printf("%s{\"pause_ms\":%u,\"set\":[", i ? "," : "", static_cast<unsigned>(buf[i].pause_ms));
                for (int j = 0; j < buf[i].n; ++j)
                    printf("%s[%u,%d]", j ? "," : "", static_cast<unsigned>(buf[i].a[j].motor), static_cast<int>(buf[i].a[j].deg));
                printf("]}");
            }
            printf("]}");
        }
    }
    printf("\n]}\n");
    return 0;
}
