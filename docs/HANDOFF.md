# HANDOFF — estado do projeto aracno-fpga (2026-11-25)

Documento para uma IA (ou pessoa) que vai continuar o projeto sem ter visto as sessões anteriores. Leia nesta ordem:
este arquivo → `CLAUDE.md` (regras) → `docs/Home.md` (mapa do vault) → as ADRs aceitas em `docs/10-Decisoes/` → a spec em que for trabalhar.

Repositório: **`LuisPazzanese/aracno-fpga` (privado)**. O antigo o repositório antigo do Felipe é o mesmo histórico até `8f05b8d` e está público; o Felipe deve torná-lo privado/arquivá-lo. No clone do Luiz o remoto antigo se chama `felipe`.

## 1. O projeto em 5 linhas
- Robô: **Terasic Spider** (hexápode, 18 servos MG996R) + **DE0-Nano-SoC** (Cyclone V: FPGA + ARM Cortex-A9, Linux Yocto 2015, kernel 3.13) + **Servo Motor Card (SMK)**.
- Objetivo atual (ADR-012, pivô **"mímica"**): a aranha **copia gestos** de uma pessoa, como num espelho. Braço direito levantado → levanta a pata da frente esquerda; braço esquerdo → pata da frente direita; aceno ("oi") → acena 3× com a pata. A marcha e o aceno são os da Terasic (`CSpider`); a IA decide, não aprende a andar (ADR-004).
- Visão (ADR-012, aceita; substitui em parte a ADR-011): **Raspberry Pi 4 em cima da aranha** com a **RealSense R200** (só USB 3.0; não liga na DE0). No Pi, MediaPipe Pose (lite) + classificador de gestos treinado por nós. O Pi manda **só o gesto** por UDP (cabo direto) à DE0, que decide e move com a camada de segurança e o watchdog da FPGA. Sem ROS, sem LiDAR, sem reconhecimento na FPGA.
- Todo código é escrito por IA. Luiz e Felipe decidem, medem no lab e revisam.
- Disciplina de Embarcados (Insper). O professor pediu Pi + ROS + reconhecimento na FPGA (ADR-011); o pivô para a mímica é do Luiz e **falta Felipe e professor confirmarem a ADR-012**. O LiDAR SLAMTEC Mapper M1M1 do professor ficou fora.

## 2. Arquitetura atual
```mermaid
flowchart LR
  R200["R200 (USB 3.0, V4L2 cor 640×480)"] --> Pi["Raspberry Pi 4 · Ubuntu 24.04<br/>pi/mimica: MediaPipe Pose + regras/MLP<br/>preview MJPEG :8080"]
  Pi -- "UDP 5600 AJG1 (gesto) · eth0 10.0.0.1" --> ARM
  ARM -- "UDP 5601 AJS1 (pose, movimento, link)" --> Pi
  subgraph DE0["DE0-Nano-SoC · eth0 10.0.0.2"]
    ARM["ARM / Linux 3.13<br/>aracno --mimica (laço 50 Hz, segurança)"]
    FPGA["FPGA<br/>20× PWM Terasic → medula (watchdog) → pinos<br/>SPI display · PIOs"]
    ARM <-->|"ponte LW 0xFF200000"| FPGA
  end
  FPGA --> Servos["18 servos (SMK)"]
```

## 3. Estado por spec
| Spec | Status | Resumo |
|---|---|---|
| S00 visão | aprovada | objetivo e prompt mestre |
| S01 dia 1 / S02 toolchain | concluídas | UART, backup do SD, toolchain musl em Docker |
| S03 firmware base e segurança | em-andamento | laço 50 Hz, camada de segurança, PwmBank, `Spider`, log binário. Na placa: `stand` ok (p99 20,0 ms). Robô **nunca ficou em pé** com bateria (bateria fraca → corte da SMK) |
| S04 rosto/balão | aprovada | Canvas/Face/sprites + driver ILI9341 |
| S05 simulador e política | em-andamento | gym + Q-learning; política 6,6 % × FSM 5,9 %; teto ~14 % porque sem visão não distingue pessoa de parede |
| S06 cabeça pan/tilt | rascunho | limites pan ±60°, tilt ±25° (usados pela S11). Nenhum código de cabeça no firmware ainda |
| S08 FPGA GPIO_0 + display + cabeça | em-andamento | SPI do display e PIOs na FPGA, pwm18/19 da cabeça. `--face-demo` ok na placa |
| S09 câmera OV7670 | **suspensa** | RTL/firmware prontos; a câmera não respondeu (3,3 V provável). Substituída pela R200 (ADR-011) |
| S10 enlace Pi↔DE0 (profundidade) | **substituída** | pela S13 (ADR-012) |
| S11 medula na FPGA | **suspensa** | implementada e testada na placa (ver §4). Watchdog e PWM em uso; visão sem uso. Falta o teste com servos |
| S12 pose e gestos no Pi | aprovada | `pi/mimica/` no Pi; **6,5–8,5 fps com pessoa** (critério ok), sem `--rotate`; sessão **s1 (luiz) gravada** e commitada; falta a s2 para treinar/testar (meta 0,90; preliminar dentro da s1: 0,865) |
| S13 enlace de gestos + firmware de mímica | aprovada | revisado (Opus APROVADO); **[LAB] na placa com a aranha no chão**: espelho, aceno ×3, link perdido → `M_LOWER_LF` em 0,95 s, AJS1 no Pi, reação ~240 ms. DE0 em 10.0.0.2 fixo. **2026-12-02: mímica ao vivo com a câmera funcionou** (braços e aceno); a DE0 reiniciou num aceno (bateria). Novo `--costas` (câmera atrás: braço direito → RF, aceno com a LF, `M_WAVE_LF`), Opus APROVADO, **falta testar na aranha** |
| S14 montagem mínima e demo | aprovada | suporte com as medidas reais (R200 130×20×10); a 1ª impressão (furos a 60 mm) não alinhou, acrílico remedido com paquímetro (61,5–63 mm) → **62,5 mm** centro a centro, furo 3,6; reimpressão em 2026-11-26; depois montar, `stand` com carga e vídeo |

## 4. Trabalho anterior: S11 "medula" (2026-11-06 a 2026-11-11)
Bloco Verilog `fpga/medula/medula.v` na ponte LW em `0x20000` (span `0x20000`, ID `0x4D454431` "MED1"), entre as saídas dos 20 PWMs da Terasic e os pinos:
- **Visão:** recebe um quadro de profundidade 160×120×8 bits escrito pelo ARM, mantém um modelo de fundo, acha a mancha "mais perto que o fundo" (pessoa) e devolve centro, tamanho, profundidade mínima/média e bbox em **385 µs fixos** (19 285 ciclos).
- **A — olhar que segue:** PWM próprio de pan/tilt com slew e limites fixos (833–2167 µs / 1222–1778 µs).
- **B — reflexo de susto:** aproximação rápida dentro de NEAR → tilt sobe ao máximo na hora, sem passar pelo ARM.
- **E — watchdog de servos:** se o ARM não chutar por 100 ms, corta os 20 PWMs sem deformar pulso (inclusive fonte presa em 1).
- Contrato completo (registradores, algoritmo bit a bit): `docs/20-Specs/S11-medula-fpga.md`.
- Firmware: modelo de referência C++ bit a bit (`firmware/src/medula/model.*`), driver (`medula.*`), cenas de teste (`scenes.*`), watchdog no laço (`firmware/src/app/main.cpp`; `--hz` agora 20..200), modos `--medula-id`, `--medula-test`, `--medula-wd`.
- **Evidência na placa (2026-11-11):** `--medula-test` 0 divergências entre FPGA e modelo; watchdog cortou em 101 ms; `--face-demo` sem regressão. Build: 12 354/15 880 ALMs (78 %), 101/270 M10K, timing positivo, pinos idênticos ao build anterior.
- Pendências da S11: seção "Pendente" da spec (3 sugestões de RTL/TB da revisão Opus, a principal: possível pulso colado na troca de fonte da cabeça) e o teste `stand` + `kill -STOP` com servos.

## 5. Pi 4 e R200 (2026-11-06, atualizado 2026-11-25)
Medições de 2026-11-06 em `docs/30-Medicoes/2026-11-06-raspberry-pi-4.md`.
- Pi: hostname `aracno-pi`, usuário `aracno`, só chave SSH (a do PC do Luiz), `sudo` sem senha, Wi-Fi `embarcados-IoT` (rede do lab; de casa não alcança). `ssh aracno@aracno-pi.local`.
- Mímica no Pi: código em `pi/mimica/` (README lá). `pi/mimica/deploy.sh` copia para `~/mimica/`; `~/mimica/install.sh` montou o venv `~/mimica-venv` (mediapipe 0.10.18, opencv-contrib 4.10.0, numpy 1.26.4) e baixou `~/mimica/models/pose_landmarker_lite.task`. Rodar: `~/mimica-venv/bin/python ~/mimica/run.py --preview 8080` (preview em `http://aracno-pi.local:8080`).
- Rede: `eth0` fixa em **10.0.0.1/24** (`/etc/netplan/60-eth0-de0.yaml`; o `60-eth0-mapper.yaml` foi removido); a internet segue pelo Wi-Fi. A DE0 vai em 10.0.0.2 (`tools/board-net.sh`).
- R200: a cor sai por V4L2 sem SDK (`/dev/video4`, YUYV 640×480; `camera.py` acha o nó pelo `v4l2-ctl`). A librealsense v1.12.1 com patch (`pi/r200/`) só é necessária para profundidade, que a mímica não usa.
- Desempenho medido (2026-11-25, sem pessoa no quadro, câmera olhando o teto): **3,8–7,0 fps** a 640×480 e **5,8–7,6 fps** a 320×240. `vcgencmd get_throttled` passou de `0x0` para **`0x50000`** (subtensão e throttling já ocorreram desde o boot) depois da instalação e dos testes: a fonte atual do Pi não segura carga.

## 6. Como trabalhar (comandos que funcionam)
| O quê | Comando |
|---|---|
| Testes de host (C++) | `make -C firmware test` → tem de terminar em `testes ok` |
| Firmware ARM estático | `tools/cross-build.sh` (Docker `aracno-tc`, musl GCC 11.2) → `firmware/build/aracno` |
| Simular o RTL | `fpga/medula/sim.sh` (Questa FSE do Quartus 25.1: `~/altera_lite/25.1std/questa_fse`), `fpga/cam/sim.sh` |
| Gerar o `.rbf` | `fpga/build.sh ~/dev/aracno_fpga_work/<dir>` (~18 min; Quartus Prime Lite 25.1std em `~/altera_lite/25.1std/quartus`). Sai com 1 se o `hps_0.h` mudar: copie-o para `fpga/hps_0.h` (sem `\r`) e rode os testes |
| Falar com a placa | `python3 tools/uart.py run "cmd"` · `push local /home/root/x` (confere md5; até 1000 pedaços) · `boot` |
| Trocar o `.rbf` sem tirar o cartão | comprimir com `gzip -9`, `push`, `gunzip` na placa, montar `/dev/mmcblk0p1` em `/tmp/p1`, copiar como `soc_system.rbf`, `sync`, `reboot` |

## 7. Estado físico (2026-11-11; firmware atualizado em 2026-12-02)
- microSD da DE0, partição 1: `soc_system.rbf` = **S11** (md5 `1bac02c6…`), `soc_system.rbf.s09` (S09), `soc_system.rbf.orig` (**fábrica**, nunca sobrescrever).
- `/home/root/aracno` = firmware `b16c4c8` (`--mimica --costas`; 230 892 B, md5 `c4857610…`). `/etc/inittab` com o app `spider` da Terasic comentado (`/etc/inittab.orig` guarda o original).
- `.rbf` gerados ficam fora do git, em `~/dev/aracno_fpga_work/` do PC do Luiz (`soc_system_s11.rbf`, SHA-256 `cd7c6c92…`). Quem não tiver esse diretório regenera com `fpga/build.sh`.
- Backup do cartão original: `~/dev/aracno_backup/spider-sd-original.img` (PC do Luiz).

## 8. Armadilhas conhecidas (já custaram horas)
- **LED vermelho na SMK + DE0 toda apagada = corte do CPLD** (bateria < 5,9 V por 2 s ou > 65 W por 0,2 s). Desligar a chave da SMK e carregar a bateria. Testes de software: DE0 na fonte 5 V do jack dela, **SMK desligada**.
- **O Pi tem de ter fonte própria.** Em 2026-11-25, com o Pi alimentado pela aranha, o corte da SMK ao iniciar `--mimica` (pico do `M_STAND`, bateria com 3 LEDs) derrubou DE0 **e** Pi juntos. Antes de qualquer teste com servos: bateria cheia e Pi num power bank ou na fonte dele.
- **Bateria:** 2026-11-25: uma bateria fez o roteiro inteiro da mímica uma vez e cortou (WARN vermelho na SMK) nas 2 rodadas seguintes, no `M_STAND` e no `M_SLEEP_POSE`. Para a demo: bateria **recém-carregada** e poucas rodadas por carga.
- **Mexer na UART durante o boot para a DE0 no prompt do U-Boot** (`SOCFPGA_CYCLONE5 #`). Esperar ~40 s depois de ligar antes de usar o `uart.py`, ou mandar `boot` para seguir.
- **`/dev/ttyUSB0` existe mesmo com a DE0 desligada** (o FT232 é alimentado pelo USB). Placa ligada = LED9 aceso.
- A DE0 tem dois mini-USB: **UART** (do lado do Ethernet, `0403:6001`) e **USB-Blaster II** (`09fb:6810`). Só a UART dá shell.
- **Endereço sem escravo na ponte LW cai no pwm17**: todo driver lê o ID antes de escrever qualquer coisa (padrão em `cam/ov7670.cpp` e `medula/medula.cpp`).
- O PWM da Terasic só começa a rampa depois de uma escrita de `HIGH_DUR == 75000` (o `high_dur_temp` pula para 0° nessa hora); o ABORT só vale no fim do período, e a rampa continua com ABORT=1. Desde 2026-12-02 o firmware arma assim **com a saída desligada** (`PwmBank::arm_dark`) e solta um servo por vez já na pose deitada: as patas não esticam mais no início (S03).
- `/dev/watchdog` do Linux **reinicia o SoC** ao abrir (`docs/00-Inbox/watchdog-dw-wdt-reinicia.md`); por isso o watchdog de servos foi para a FPGA (S11).
- Leitor de microSD do PC: só `udisksctl unmount`, **nunca `power-off`**. Cartão defeituoso trava o leitor; só volta com reboot do PC.
- BusyBox 1.20: sem `od -A`, sem `devmem`. A UART mistura mensagens `dwc2 … Overcurrent` do kernel: filtrar.
- R200 só USB 3.0; a DE0 só tem USB 2.0 e o kernel não tem V4L2 (testado: nenhuma enumeração).

## 9. Regras do processo (resumo do CLAUDE.md e ADR-008)
- Fluxo: Inbox → spec (`/spec`) → plano em plan mode → **humano aprova** → implementar → testes/build → revisão → commit → diário.
- Papéis: **Fable** planeja e aprova o plano (com crítica de outro Fable em contexto limpo); **Sonnet** escreve (subagente `task`); **Opus** revisa (agente `reviewer`, critérios em `.claude/agents/reviewer-seguranca.md`). Nada de servos/segurança/FPGA é commitado sem APROVADO do revisor.
- Todo RTL tem testbench com **mutações** (erros plantados que o teste tem de pegar).
- Nunca marcar critério [LAB] como verificado sem log/foto do humano.
- `docs/10-Decisoes/` só muda com aprovação explícita do Luiz/Felipe.
- C++11, sem exceções/RTTI, sem alocação no laço, binário estático. Português em tudo. Citar fonte; o resto é `[INFERÊNCIA]`.

## 10. Próximos passos sugeridos (em ordem)
1. **[LAB] Carregar a bateria da aranha.** Em 2026-11-25 ela fez o roteiro inteiro uma vez e depois cortou duas vezes (WARN vermelho na SMK). O Pi fica **sempre** na fonte própria.
2. **[LAB] Imprimir `pi/mimica/suporte_r200.stl`** (PLA, 4 perímetros, 30 %, deitado como sai do STL), parafusos M3x12 + porca; R200 com fita dupla-face; Pi + power bank com velcro, perto do centro. Conferir a frente com `./aracno --demo walk 2 --sensors 0x20`. Depois: `./aracno --demo stand --sensors 0x20 --speed 20 --max-s 12` com tudo a bordo, sem WARN, `vcgencmd get_throttled` = `0x0`.
3. **[LAB] Roteiro inteiro da S13 pelo Pi** (bateria cheia): placa `./aracno --mimica --sensors 0x20 --speed 30`; Pi `python3 ~/mimica/tools/gesture_send.py --de0 10.0.0.2 braco_dir:3 neutro:2 braco_esq:3 oi:3 neutro:4 braco_dir:8`. Esperar ~40 s depois de ligar a DE0 antes de usar a UART (senão ela para no U-Boot; `boot` resolve).
4. **[LAB] s2 e treino (S12 passo 8):** outro dia/roupa, idealmente o Felipe também. **Conferir o enquadramento antes de gravar** (README). `rsync -a aracno-pi:~/mimica/data/ pi/mimica/data/`; no PC (venv Python 3.12) `train.py --train s1 --test s2` → ≥ 0,90; `deploy.sh` leva o `model/` ao Pi. Até lá, `run.py --classifier rules`.
5. **Demo e vídeo (S14 passo 10)**, roteiro de 6 passos; vídeo em `~/dev/aracno_media/`, sha256 na S14. Confirmar a ADR-012 com Felipe e professor.
6. Fora da mímica: teste `stand` + `kill -STOP` com servos (fecha o [LAB] do watchdog da S11).

## 11. Histórico resumido
| Data | Marco |
|---|---|
| 2026-10-22 | estrutura do repo/vault, dia 1 na UART, backup do SD, toolchain, S03 na placa |
| 2026-10-28 | display na FPGA (S08) |
| 2026-10-29 | câmera OV7670 na FPGA (S09) pronta no PC; lab parou por corte da SMK |
| 2026-10-30 | R200/PS3 Eye não funcionam na DE0 → professor propõe Pi + ROS + reconhecimento na FPGA (ADR-011) |
| 2026-11-06 | Pi 4 na rede, R200 com profundidade no Pi, LiDAR Mapper lido; plano S11 aprovado pelo Fable |
| 2026-11-09 | S11 implementada (Sonnet), revisada (Opus), `.rbf` gerado |
| 2026-11-11 | S11 testada na placa (0 divergências, watchdog 101 ms); repo renomeado para `aracno-fpga` (privado) |
| 2026-11-25 | pivô "mímica" (ADR-012): S12–S14, `pi/mimica/` instalado no Pi, firmware `--mimica` revisado (Opus APROVADO após 1 bloqueio: `M_LOWER_LF`) |

Diários detalhados: `docs/50-Diario/`.
