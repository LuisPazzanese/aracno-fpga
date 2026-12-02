// aracno — laço de controle do HPS (S03).
//   sensores → cérebro (demo/política) → segurança → servos, a 50 Hz, com watchdog e log.
// Uso: aracno [--demo stand|walk N|turn N|esticar|deitar|dancar | --policy] [--sensors 0xMASK | --no-sensors] [--no-watchdog]
//             [--speed S] [--apoio N] [--log ARQ] [--hz H] [--max-s S]   (--hz aceita 20..200: o watchdog da medula, 100 ms, exige >= 20 Hz; fora da faixa volta a 50)
//   --apoio N (1..3, padrão 2): nível do "balanço" antes de erguer uma pata da frente (M_RAISE_x/M_WAVE*): as 5 patas de apoio descem a foot 55 (corpo mais baixo) e o canto de trás do outro lado +8°/12°/16° (a metade nas patas MO e BX). Vale em todo modo.
//   --policy: levanta (M_STAND) e depois entrega o comando à política aprendida (brain/weights.h).
//   --mimica [--port N] [--costas] [--dorme-s N]: copia os gestos recebidos do Pi por UDP (AJG1, porta 5600; status AJS1 na 5601) (S13).
//             Sem limite de tempo (Ctrl-C sai); só levanta/baixa uma pata da frente e acena, nunca anda. Use --sensors 0x20.
//             Standby: começa deitada com os servos desligados e só o "oi" a acorda (boot completo, teste de cada pata) e já acena; sem pessoa por N s
//             (--dorme-s N, padrão 15; 0 = nunca dorme e levanta ao ligar) ela deita e desliga os servos.
//             --costas: câmera atrás da aranha (a pessoa a vê de costas): braço dir → pata dir, braço esq → pata esq, e o aceno inverte o lado (o cérebro decide M_WAVE ou M_WAVE_LF; só com --mimica).
//   --spi-loopback | --face-demo [S]: bancada do display na FPGA (app/bench.h, S08); não tocam nos servos.
//   --cam-id | --cam-raw | --cam-demo [S] [--phase 0|1]: bancada da câmera OV7670 (app/bench.h, S09); idem.
//   --medula-id | --medula-test | --medula-wd: bancada do bloco medula na FPGA (app/bench.h, S11); idem.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <csignal>
#include <sched.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

#include "aracno/types.h"
#include "aracno/log.h"
#include "aracno/qsys.h"
#include "hal/clock.h"
#include "hal/lwbridge.h"
#include "hal/watchdog.h"
#include "motor/pwm.h"
#include "motor/spider.h"
#include "sense/sensors.h"
#include "safety/safety.h"
#include "app/demo.h"
#include "app/mimica.h"
#include "net/gesture_link.h"
#include "brain/policy.h"
#include "medula/medula.h"
#include "app/bench.h"

#ifndef ARACNO_GIT_REV
#define ARACNO_GIT_REV "unknown"
#endif

using namespace aracno;

namespace {

volatile sig_atomic_t g_stop = 0;
void on_signal(int) { g_stop = 1; }

// LEDs do DE0 via PIO Qsys (qsys::LED_PIO_BASE, 7 bits): bit0 heartbeat, bit5 abort neste ciclo, bit6 travado.
const uint32_t LED_PIO_BASE = qsys::LED_PIO_BASE;

motor::Motion motion_for(uint8_t action) {
    switch (action) {
    case FORWARD:    return motor::M_FORWARD;
    case BACKWARD:   return motor::M_BACKWARD;
    case TURN_LEFT:  return motor::M_ROTATE_L;
    case TURN_RIGHT: return motor::M_ROTATE_R;
    case CROUCH:     return motor::M_CROUCH;
    case LUNGE:      return motor::M_LUNGE;
    default:         return motor::M_NONE;   // STOP, HEAD_* (cabeça em S06)
    }
}

// Nomes de motor::Motion na ordem do enum (log da mímica; a ordem é conferida pelo static_assert abaixo).
const char* const MOTION_NAMES[] = {
    "M_NONE", "M_STAND", "M_FORWARD", "M_BACKWARD", "M_ROTATE_L", "M_ROTATE_R", "M_TILT_F", "M_TILT_B", "M_TILT_L", "M_TILT_R",
    "M_TILT_N", "M_CROUCH", "M_LUNGE", "M_SLEEP_POSE", "M_ZERO", "M_LIE", "M_RAISE_RF", "M_RAISE_LF", "M_WAVE", "M_LOWER_LF", "M_WAVE_LF", "M_LOWER_RF", "M_LIE_DOWN", "M_DANCE"};
static_assert(sizeof MOTION_NAMES / sizeof MOTION_NAMES[0] == motor::N_MOTIONS, "MOTION_NAMES fora de sincronia com motor::Motion");

struct Hist {   // histograma do período do laço: faixas de 250 us até 50 ms, + estouro
    static const int NB = 200;
    uint32_t bin[NB + 1];
    uint32_t n, max_us;
    Hist() : n(0), max_us(0) { std::memset(bin, 0, sizeof bin); }
    void add(uint32_t us) { ++n; if (us > max_us) max_us = us; uint32_t b = us / 250; if (b > NB) b = NB; ++bin[b]; }
    uint32_t pct(double p) const {
        uint32_t acc = 0; for (int i = 0; i <= NB; ++i) { acc += bin[i]; if (acc >= p * n) return i * 250; } return NB * 250;
    }
};

}  // namespace

int main(int argc, char** argv) {
    app::Demo::Mode mode = app::Demo::STAND;
    int cycles = 0, speed = 50, hz = 50, max_s = 0, apoio = 2, dorme_s = 15;
    uint8_t sensors_mask = 0x7F;
    bool use_wd = false;   // PENDENTE S03: abrir /dev/watchdog reinicia o SoC (ver docs/00-Inbox/watchdog-dw-wdt-reinicia.md)
    bool use_policy = false, use_mimica = false, demo_given = false, port_given = false, costas = false, dorme_given = false;
    int udp_port = 5600;
    const char* log_path = "/home/root/aracno.log";
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--demo") && i + 1 < argc) {
            const char* m = argv[++i];
            demo_given = true;
            if (!std::strcmp(m, "stand")) mode = app::Demo::STAND;
            else if (!std::strcmp(m, "esticar")) mode = app::Demo::ESTICAR;
            else if (!std::strcmp(m, "deitar")) mode = app::Demo::DEITAR;
            else if (!std::strcmp(m, "dancar")) mode = app::Demo::DANCAR;
            else if (!std::strcmp(m, "walk")) { mode = app::Demo::WALK; cycles = (i + 1 < argc) ? std::atoi(argv[++i]) : 1; }
            else if (!std::strcmp(m, "turn")) { mode = app::Demo::TURN; cycles = (i + 1 < argc) ? std::atoi(argv[++i]) : 1; }
        } else if (!std::strcmp(argv[i], "--policy")) { use_policy = true; mode = app::Demo::STAND; }
        else if (!std::strcmp(argv[i], "--mimica")) { use_mimica = true; mode = app::Demo::STAND; }
        else if (!std::strcmp(argv[i], "--costas")) costas = true;
        else if (!std::strcmp(argv[i], "--port") && i + 1 < argc) {
            udp_port = std::atoi(argv[++i]); port_given = true;
            if (udp_port < 1 || udp_port > 65535) { std::fprintf(stderr, "--port: 1..65535\n"); return 2; }
        }
        else if (!std::strcmp(argv[i], "--spi-loopback")) return app::spi_loopback();
        else if (!std::strcmp(argv[i], "--face-demo")) {
            unsigned sec = (i + 1 < argc && argv[i + 1][0] != '-') ? std::strtoul(argv[++i], 0, 0) : 6u;
            return app::face_demo(sec);
        }
        else if (!std::strcmp(argv[i], "--cam-id")) return app::cam_id();
        else if (!std::strcmp(argv[i], "--medula-id")) return app::medula_id();
        else if (!std::strcmp(argv[i], "--medula-test")) return app::medula_test();
        else if (!std::strcmp(argv[i], "--medula-wd")) return app::medula_wd();
        else if (!std::strcmp(argv[i], "--cam-raw")) return app::cam_raw();
        else if (!std::strcmp(argv[i], "--cam-demo")) {
            unsigned sec = (i + 1 < argc && argv[i + 1][0] != '-') ? std::strtoul(argv[++i], 0, 0) : 10u;
            int phase = 0;
            if (i + 2 < argc && !std::strcmp(argv[i + 1], "--phase")) {
                const char* p = argv[i + 2];
                if ((p[0] != '0' && p[0] != '1') || p[1]) { std::fprintf(stderr, "--phase: 0 ou 1\n"); return 2; }
                phase = p[0] - '0';
                i += 2;
            }
            if (i + 1 < argc) { std::fprintf(stderr, "argumento desconhecido após --cam-demo: %s\n", argv[i + 1]); return 2; }
            return app::cam_demo(sec, phase);
        }
        else if (!std::strcmp(argv[i], "--sensors") && i + 1 < argc) sensors_mask = static_cast<uint8_t>(std::strtoul(argv[++i], 0, 0));
        else if (!std::strcmp(argv[i], "--no-sensors")) sensors_mask = 0;
        else if (!std::strcmp(argv[i], "--no-watchdog")) use_wd = false;
        else if (!std::strcmp(argv[i], "--watchdog")) use_wd = true;
        else if (!std::strcmp(argv[i], "--speed") && i + 1 < argc) speed = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--apoio") && i + 1 < argc) {
            apoio = std::atoi(argv[++i]);
            if (apoio < 1 || apoio > 3) { std::fprintf(stderr, "--apoio: 1..3\n"); return 2; }
        }
        else if (!std::strcmp(argv[i], "--dorme-s") && i + 1 < argc) {
            dorme_s = std::atoi(argv[++i]); dorme_given = true;
            if (dorme_s < 0 || dorme_s > 86400) { std::fprintf(stderr, "--dorme-s: 0..86400 (0 = nunca dorme)\n"); return 2; }
        }
        else if (!std::strcmp(argv[i], "--hz") && i + 1 < argc) hz = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--max-s") && i + 1 < argc) max_s = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--log") && i + 1 < argc) log_path = argv[++i];
        else { std::fprintf(stderr, "argumento desconhecido: %s\n", argv[i]); return 2; }
    }
    if (use_mimica && (demo_given || use_policy)) { std::fprintf(stderr, "--mimica não combina com --demo nem --policy\n"); return 2; }
    if (port_given && !use_mimica) { std::fprintf(stderr, "--port só vale com --mimica\n"); return 2; }
    if (costas && !use_mimica) { std::fprintf(stderr, "--costas só vale com --mimica\n"); return 2; }
    if (dorme_given && !use_mimica) { std::fprintf(stderr, "--dorme-s só vale com --mimica\n"); return 2; }
    // S11: o watchdog da medula (100 ms) e chutado a cada periodo do laco; abaixo de 20 Hz dispararia sozinho.
    if (hz < 20 || hz > 200) hz = 50;
    if (mode == app::Demo::STAND && max_s == 0 && !use_mimica) max_s = 30;   // --mimica não tem limite de tempo: Ctrl-C ou --max-s
    if (mode == app::Demo::DEITAR && max_s == 0) max_s = 30;
    if (mode == app::Demo::DANCAR && max_s == 0) max_s = 60;   // levanta, dança uma vez e segura em pé até 60 s ou Ctrl-C
    if (mode == app::Demo::ESTICAR && max_s == 0) max_s = 300;   // encaixe dos braços: segura até 5 min ou Ctrl-C
    const uint64_t period_us = 1000000u / static_cast<uint64_t>(hz);

    std::printf("aracno rev=%s demo=%d ciclos=%d sensores=0x%02x watchdog=%d hz=%d dorme_s=%d apoio=%d\n",
                ARACNO_GIT_REV, mode, cycles, sensors_mask, use_wd, hz, use_mimica ? dorme_s : 0, apoio);

    // Mímica: a porta UDP abre ANTES de qualquer acesso ao hardware (falha → nada foi tocado).
    net::GestureLink link;
    if (use_mimica) {
        if (!link.open(static_cast<uint16_t>(udp_port))) {
            std::fprintf(stderr, "mimica: porta %d ocupada/indisponível\n", udp_port);
            return 1;
        }
        std::printf("mimica: escutando UDP %d (status AJS1 -> porta %u do emissor)\n", udp_port, static_cast<unsigned>(net::GestureLink::STATUS_PORT));
        if (costas) std::printf("mimica: costas=1\n");
    }

    // Sinais antes de tocar em hardware: qualquer saída passa pelo ABORT do fim.
    std::signal(SIGINT, on_signal);
    std::signal(SIGTERM, on_signal);
    std::signal(SIGHUP, on_signal);   // queda da sessão da UART

    // Tempo real: trava o que já está mapeado (código, pilha, dados). NUNCA MCL_FUTURE: ele faria o
    // kernel pré-tocar o mapeamento de /dev/mem e ler periféricos do HPS → reset do SoC (teste 1, dia 1).
    if (mlockall(MCL_CURRENT) != 0) std::perror("mlockall (continuando)");
    // musl devolve ENOSYS para sched_setscheduler; via syscall direta funciona (kernel PREEMPT_NONE:
    // o ganho é limitado; medimos no histograma).
    sched_param sp; sp.sched_priority = 50;
    if (syscall(SYS_sched_setscheduler, 0, SCHED_FIFO, &sp) != 0) std::perror("SCHED_FIFO (continuando)");

    hal::LwBridge bridge;
    if (!bridge.open()) { std::fprintf(stderr, "ponte lightweight: /dev/mem falhou\n"); return 1; }
    motor::PwmBank pwm;
    pwm.init(&bridge);
    motor::Spider spider;
    spider.attach(&pwm);
    spider.set_speed(speed);
    spider.set_apoio(apoio);

    sense::SensorConfig scfg;
    scfg.installed = sensors_mask;
    sense::Sensors sensors;
    uint8_t alive = sensors.init(scfg);
    std::printf("sensores pedidos=0x%02x respondendo=0x%02x\n", sensors_mask, alive);

    safety::Safety safety;
    app::Demo demo(mode, cycles, static_cast<uint8_t>(speed));
    app::Mimica mimica(static_cast<uint8_t>(speed), costas, static_cast<uint32_t>(dorme_s) * 1000u);
    Policy policy;
    if (use_policy) {
        if (!policy.self_test()) { std::fprintf(stderr, "politica: self_test falhou (weights.h x policy_vectors.h)\n"); pwm.abort_all(true); return 1; }
        std::printf("politica: weights %s\n", policy.weights_sha());
        if (sensors_mask == 0) std::printf("AVISO: --policy sem sensores: a politica vai agir sobre zeros\n");
    }

    // Armamento no escuro (PwmBank::init deixou os 18 servos em ABORT=1): escreve HIGH_DUR=75000 e leva a rampa à pose de partida
    // com a saída desligada, para nenhum servo ver 0°. Antes do laço e do watchdog da medula (que só é armado mais abaixo);
    // bloqueia ~40 ms + a rampa (≤ 2 s). --demo esticar parte de 0° (é o que ele vai fazer); os demais, da pose deitada.
    {
        float start_pose[motor::PwmBank::N];
        if (mode == app::Demo::ESTICAR) for (int m = 0; m < motor::PwmBank::N; ++m) start_pose[m] = 0.0f;
        else motor::Spider::lie_pose(start_pose);
        if (!pwm.arm_dark(start_pose)) std::printf("AVISO: armamento no escuro não terminou em 2 s; a rampa segue sozinha\n");
    }
    // Standby: os servos já estão soltos (ABORT=1) na pose deitada; Spider::sleep() só registra o estado (start() passa a exigir M_STAND).
    // Nada se move; a aranha espera o "oi".
    app::Mimica::State mstate = mimica.state();
    if (use_mimica && dorme_s > 0) { spider.sleep(); std::printf("mimica: dormindo (aguardando oi)\n"); }

    // Watchdog: a spec exige antes do bote perto de pessoas; hoje é opt-in (--watchdog) porque
    // abrir /dev/watchdog no kernel 3.13 reinicia o SoC — pendência documentada no Inbox.
    hal::Watchdog wd;
    if (use_wd) {
        if (!wd.open(5)) { std::fprintf(stderr, "/dev/watchdog indisponível\n"); pwm.abort_all(true); return 1; }
        std::printf("watchdog armado: %u s (clock %u Hz)\n", wd.timeout_s(), wd.clock_hz());
    } else {
        std::printf("AVISO: sem watchdog de hardware (pendencia S03b); processo travado = servos congelados\n");
    }

    FILE* log = std::fopen(log_path, "wb");
    if (!log) std::perror("log (continuando sem)");
    static char logbuf[1 << 16];
    if (log) std::setvbuf(log, logbuf, _IOFBF, sizeof logbuf);   // write() no microSD só a cada 64 KiB

    Obs obs; std::memset(&obs, 0, sizeof obs);
    for (int s = 0; s < N_SENSORS; ++s) obs.age_ms[s] = AGE_NEVER;
    Hist hist;
    uint64_t next = hal::now_us() + period_us;
    uint64_t last = hal::now_us();
    const uint64_t t_end = max_s ? last + static_cast<uint64_t>(max_s) * 1000000u : 0;
    uint32_t cycle = 0;
    uint8_t last_reason = safety::RS_OK;
    bool stood_msg = false;
    bool link_was_ok = false;
    int exit_code = 0;

    // Watchdog de servos na FPGA (S11): armado IMEDIATAMENTE antes do laço, depois de toda a inicialização
    // (nenhum `return` entre aqui e o laço: um return deixaria o watchdog armado sem quem o chute).
    // wd_disable() antes zera um TRIPPED de execução anterior. Sem attach() (rbf antigo) nada é escrito.
    static medula::Medula med;
    if (med.attach(&bridge)) { med.wd_disable(); med.wd_enable(100); }
    else std::printf("AVISO: medula ausente (rbf antigo): sem watchdog de servos em hardware\n");

    while (!g_stop) {
        hal::sleep_until_us(next);
        uint64_t now_us = hal::now_us();
        uint32_t now_ms = static_cast<uint32_t>(now_us / 1000u);
        uint32_t dt = static_cast<uint32_t>(now_us - last);
        last = now_us;
        next += period_us;
        if (now_us > next) next = now_us + period_us;   // atrasou mais de um período: ressincroniza
        if (cycle) hist.add(dt);
        ++cycle;

        // 1. sensores (I2C bloqueante nesta thread: se demorou mais que stale_ms, nada é fresco)
        sensors.sample(&obs, now_ms);
        if (sensors.last_sample_ms() > safety.limits().stale_ms)
            for (int s = 0; s < N_SENSORS; ++s) if (obs.age_ms[s] != AGE_NEVER) obs.age_ms[s] = 0xFFFE;

        // 2. cérebro: demo até levantar; depois a política, se pedida; ou a mímica (gestos do Pi)
        bool linked = false;
        Cmd desired;
        if (use_mimica) {
            link.poll(now_ms);   // antes do cérebro: o gesto vale neste mesmo ciclo
            linked = link.linked(now_ms);
            if (linked != link_was_ok) { std::printf("[%u ms] mimica: %s\n", now_ms, linked ? "link ok" : "link perdido"); link_was_ok = linked; }
            desired = mimica.next(spider, link.last(), linked, now_ms);
            if (mimica.state() != mstate) {
                mstate = mimica.state();
                if (mstate == app::Mimica::DORMINDO) std::printf("[%u ms] mimica: dormindo\n", now_ms);
                else if (mstate == app::Mimica::ACORDANDO) std::printf("[%u ms] mimica: acordando (%s)\n", now_ms, mimica.wake_wave() ? "oi" : "levantando de novo");
                else if (mstate == app::Mimica::DEITANDO) std::printf("[%u ms] mimica: deitando (sem pessoa ha %u s)\n", now_ms, mimica.idle_ms() / 1000u);
            }
        } else {
            desired = (use_policy && demo.stood()) ? policy.act(obs) : demo.next(spider);
        }
        bool want_stand = desired.action == app::Demo::STAND_REQUEST;
        bool want_zero = desired.action == app::Demo::ZERO_REQUEST;
        bool want_lie = desired.action == app::Demo::LIE_REQUEST;
        bool want_dance_demo = !use_mimica && desired.action == app::Demo::DANCE_REQUEST;
        // Pedidos da mímica (só existem com --mimica): nenhum é marcha.
        bool want_raise_l = use_mimica && desired.action == app::Mimica::RAISE_L_REQUEST;
        bool want_raise_r = use_mimica && desired.action == app::Mimica::RAISE_R_REQUEST;
        bool want_wave = use_mimica && desired.action == app::Mimica::WAVE_REQUEST;
        bool want_wave_l = use_mimica && desired.action == app::Mimica::WAVE_L_REQUEST;
        bool want_lower = use_mimica && desired.action == app::Mimica::LOWER_REQUEST;
        bool want_lower_l = use_mimica && desired.action == app::Mimica::LOWER_L_REQUEST;
        bool want_sleep = use_mimica && desired.action == app::Mimica::SLEEP_REQUEST;
        bool want_dance = use_mimica && desired.action == app::Mimica::DANCE_REQUEST;
        bool want_mimica = want_raise_l || want_raise_r || want_wave || want_wave_l || want_lower || want_lower_l || want_sleep || want_dance;
        Cmd probe = desired;
        // levantar/esticar/deitar/gesto da mímica (inclusive deitar para dormir) = movimento no lugar para a segurança
        if (want_stand || want_zero || want_lie || want_dance_demo || want_mimica) { probe.action = CROUCH; }

        // 3. segurança
        safety::Verdict v = safety.filter(obs, probe);
        if (v.reason != last_reason) {
            std::printf("[%u ms] seguranca: %s%s\n", now_ms, safety::reason_name(v.reason), v.abort ? " (ABORT)" : "");
            last_reason = v.reason;
        }

        // 4. atuação
        if (v.abort || spider.fault()) {
            if (spider.fault() && !v.abort) std::printf("[%u ms] stepper em falha (%u timeouts): ABORT\n", now_ms, spider.step_timeouts());
            spider.abort_now();
            if (spider.fault()) break;   // FPGA/servo fora: encerra com servos soltos
        } else if (spider.aborted()) {
            spider.wake();               // escalonado: uma perna por tick, nada parte até terminar
        } else if (v.reason != safety::RS_OK) {
            spider.stop_after_step();    // segurança restringiu: termina o passo corrente e para
        } else if (want_stand && v.cmd.action == CROUCH) {
            if (!spider.busy() && spider.current() != motor::M_STAND) {
                if (spider.start(motor::M_STAND, 1, now_ms) && use_mimica) std::printf("mimica: start M_STAND t=%u\n", now_ms);
            }
        } else if (want_zero && v.cmd.action == CROUCH) {
            if (!spider.busy() && spider.current() != motor::M_ZERO) spider.start(motor::M_ZERO, 1, now_ms);
        } else if (want_lie && v.cmd.action == CROUCH) {
            if (!spider.busy() && spider.current() != motor::M_LIE) spider.start(motor::M_LIE, 1, now_ms);
        } else if (want_dance_demo && v.cmd.action == CROUCH) {
            if (!spider.busy() && spider.current() != motor::M_DANCE) spider.start(motor::M_DANCE, 1, now_ms);
        } else if (want_sleep && v.cmd.action == CROUCH) {
            // DEITANDO: primeiro M_LIE_DOWN (só com o stepper ocioso); concluído, solta os servos (Spider::sleep) e o cérebro passa a DORMINDO.
            if (!spider.busy()) {
                if (spider.last_completed() != motor::M_LIE_DOWN) {
                    if (spider.start(motor::M_LIE_DOWN, 1, now_ms)) std::printf("mimica: start %s t=%u\n", MOTION_NAMES[motor::M_LIE_DOWN], now_ms);
                } else if (!spider.asleep()) {
                    spider.sleep();
                    std::printf("mimica: servos desligados t=%u\n", now_ms);
                }
            }
        } else if (want_mimica && v.cmd.action == CROUCH) {
            // Só com o stepper ocioso (durante um movimento o pedido é ignorado: nunca STOP no meio do M_WAVE ou do M_WAVE_LF; baixa com M_LOWER_RF após M_WAVE ou com M_LOWER_LF após M_WAVE_LF).
            motor::Motion mm = want_raise_l ? motor::M_RAISE_LF : want_raise_r ? motor::M_RAISE_RF : want_wave ? motor::M_WAVE : want_wave_l ? motor::M_WAVE_LF : want_dance ? motor::M_DANCE : want_lower_l ? motor::M_LOWER_LF : motor::M_LOWER_RF;
            if (!spider.busy() && spider.start(mm, 1, now_ms)) std::printf("mimica: start %s t=%u\n", MOTION_NAMES[mm], now_ms);
        } else {
            motor::Motion m = motion_for(v.cmd.action);
            if (m == motor::M_NONE) {
                if (spider.busy()) spider.stop_after_cycle();
            } else if (!spider.busy()) {
                spider.set_speed(v.cmd.speed);
                spider.start(m, 1, now_ms);
            } else if (spider.current() != m) {
                spider.stop_after_cycle();
            }
        }
        spider.tick(now_ms);
        if (use_mimica && cycle % 5 == 0) link.send_status(mimica.pose(), static_cast<uint8_t>(spider.current()), linked ? 1 : 0);

        // 5. sinais de vida
        uint32_t leds = ((now_ms / 500u) & 1u) | (safety.latched() ? 0x40u : 0u) | (v.abort ? 0x20u : 0u);
        bridge.write32(LED_PIO_BASE, 0, leds);
        wd.kick();
        med.wd_kick();
        if (med.wd_tripped()) {
            std::printf("medula: watchdog disparou (laço atrasou > 100 ms)\n");
            g_stop = 1;
            exit_code = 1;
        }

        // 6. log
        if (log) {
            LogRec r; std::memset(&r, 0, sizeof r);
            r.magic = LOG_MAGIC; r.version = LOG_VERSION; r.size = sizeof r;
            r.obs = obs; r.desired = desired; r.allowed = v.cmd; r.reason = v.reason; r.abort = v.abort ? 1 : 0;
            r.motion = static_cast<uint8_t>(spider.current()); r.step = static_cast<uint8_t>(spider.step_index());
            r.period_us = dt;
            r.crc = crc32_ieee(&r, sizeof r - sizeof r.crc);
            std::fwrite(&r, sizeof r, 1, log);
        }

        if (!use_policy && !use_mimica && demo.done(spider) && !spider.busy()) {
            if (mode == app::Demo::STAND) {            // fica em pé até --max-s (padrão 30 s) ou Ctrl-C
                if (!stood_msg) { std::printf("em pé; segurando posicao\n"); stood_msg = true; }
            } else if (mode == app::Demo::ESTICAR) {   // segura em 0° até --max-s (padrão 300 s) ou Ctrl-C
                if (!stood_msg) { std::printf("esticada: 18 juntas em 0° (1,5 ms); segurando — encaixe os braços; Ctrl-C solta os servos\n"); stood_msg = true; }
            } else if (mode == app::Demo::DEITAR) {    // segura deitada até --max-s (padrão 30 s) ou Ctrl-C
                if (!stood_msg) { std::printf("deitada: barriga no chão (joelhos 90°, tornozelos 45°); segurando até --max-s ou Ctrl-C\n"); stood_msg = true; }
            } else if (mode == app::Demo::DANCAR) {    // segura em pé até --max-s (padrão 60 s) ou Ctrl-C
                if (!stood_msg) { std::printf("dancou; em pé, segurando posicao até --max-s ou Ctrl-C\n"); stood_msg = true; }
            } else { std::printf("demo concluída\n"); break; }
        }
        if (t_end && now_us >= t_end) { std::printf("tempo máximo atingido\n"); break; }
    }

    // Saída: servos soltos, cão desarmado, log fechado.
    // O ABORT da Terasic só vale no fim do período corrente do PWM (latch AbortEnable em PwmEnd, ver
    // TERASIC_PWM_EX.v): espera 40 ms (> 20 ms) com o watchdog ainda armado para que nenhum pulso
    // chegue a servos já soltos; só então o desliga.
    pwm.abort_all(true);
    hal::sleep_ms(40);
    med.wd_disable();
    bridge.write32(LED_PIO_BASE, 0, 0);
    wd.close_disarm();
    if (log) std::fclose(log);
    std::printf("ciclos=%u periodo nominal=%llu us p50=%u us p99=%u us max=%u us timeouts_passo=%u erros_i2c=%u\n",
                cycle, static_cast<unsigned long long>(period_us), hist.pct(0.50), hist.pct(0.99), hist.max_us,
                spider.step_timeouts(), sensors.i2c_errors());
    return exit_code;
}
