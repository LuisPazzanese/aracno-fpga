# HANDOFF — estado do projeto aracno-fpga (2026-11-11)

Documento para uma IA (ou pessoa) que vai continuar o projeto sem ter visto as sessões anteriores. Leia nesta ordem:
este arquivo → `CLAUDE.md` (regras) → `docs/Home.md` (mapa do vault) → as ADRs aceitas em `docs/10-Decisoes/` → a spec em que for trabalhar.

Repositório: **`LuisPazzanese/aracno-fpga` (privado)**. O antigo `FelipeSuarez1/aracno_jorge` é o mesmo histórico até `8f05b8d` e está público; o Felipe deve torná-lo privado/arquivá-lo. No clone do Luiz o remoto antigo se chama `felipe`.

## 1. O projeto em 5 linhas
- Robô: **Terasic Spider** (hexápode, 18 servos MG996R) + **DE0-Nano-SoC** (Cyclone V: FPGA + ARM Cortex-A9, Linux Yocto 2015, kernel 3.13) + **Servo Motor Card (SMK)**.
- Objetivo: aranha autônoma com "cabeça" (pan/tilt + display ILI9341 com rosto e balão de texto) que **decide** comportamento (esconder no escuro, espreitar, dar o bote). A marcha é a da Terasic; a IA decide, não aprende a andar (ADR-004).
- Visão (ADR-011, aceita): **Raspberry Pi 4 em cima da aranha** com **RealSense R200** (só USB 3.0; não liga na DE0) e ROS 2 só no Pi. O Pi manda quadros de profundidade à DE0 por Ethernet; **a FPGA faz o reconhecimento** (bloco `medula`), a DE0 decide e move.
- Todo código é escrito por IA. Luiz e Felipe decidem, medem no lab e revisam.
- Disciplina de Embarcados (Insper). O professor pediu: Pi + ROS, reconhecimento na FPGA; deu também um LiDAR **SLAMTEC Mapper M1M1**.

## 2. Arquitetura atual
```mermaid
flowchart LR
  R200["R200 (USB 3.0)"] --> Pi["Raspberry Pi 4<br/>Ubuntu 24.04 · librealsense v1.12.1 (patch)"]
  Mapper["LiDAR Mapper M1M1<br/>(eth0 do Pi, TCP 1445)"] --> Pi
  Pi -. "S10 (rascunho): UDP 5600/5601 por eth1" .-> ARM
  subgraph DE0["DE0-Nano-SoC"]
    ARM["ARM / Linux 3.13<br/>firmware/ aracno (laço 50 Hz, segurança, política)"]
    FPGA["FPGA<br/>20× PWM Terasic → medula → pinos<br/>SPI display · PIOs · cam_capture (S09)"]
    ARM <-->|"ponte LW 0xFF200000"| FPGA
  end
  FPGA --> Servos["18 servos + pan/tilt (SMK)"]
  FPGA --> LCD["display ILI9341 (JP1)"]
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
| S10 enlace Pi↔DE0 | rascunho | protocolo UDP fixado; nada implementado |
| S11 medula na FPGA | em-andamento | **implementada e testada na placa** (ver §4). Falta o teste com servos |

## 4. Último trabalho: S11 "medula" (2026-11-06 a 2026-11-11)
Bloco Verilog `fpga/medula/medula.v` na ponte LW em `0x20000` (span `0x20000`, ID `0x4D454431` "MED1"), entre as saídas dos 20 PWMs da Terasic e os pinos:
- **Visão:** recebe um quadro de profundidade 160×120×8 bits escrito pelo ARM, mantém um modelo de fundo, acha a mancha "mais perto que o fundo" (pessoa) e devolve centro, tamanho, profundidade mínima/média e bbox em **385 µs fixos** (19 285 ciclos).
- **A — olhar que segue:** PWM próprio de pan/tilt com slew e limites fixos (833–2167 µs / 1222–1778 µs).
- **B — reflexo de susto:** aproximação rápida dentro de NEAR → tilt sobe ao máximo na hora, sem passar pelo ARM.
- **E — watchdog de servos:** se o ARM não chutar por 100 ms, corta os 20 PWMs sem deformar pulso (inclusive fonte presa em 1).
- Contrato completo (registradores, algoritmo bit a bit): `docs/20-Specs/S11-medula-fpga.md`.
- Firmware: modelo de referência C++ bit a bit (`firmware/src/medula/model.*`), driver (`medula.*`), cenas de teste (`scenes.*`), watchdog no laço (`firmware/src/app/main.cpp`; `--hz` agora 20..200), modos `--medula-id`, `--medula-test`, `--medula-wd`.
- **Evidência na placa (2026-11-11):** `--medula-test` 0 divergências entre FPGA e modelo; watchdog cortou em 101 ms; `--face-demo` sem regressão. Build: 12 354/15 880 ALMs (78 %), 101/270 M10K, timing positivo, pinos idênticos ao build anterior.
- Pendências da S11: seção "Pendente" da spec (3 sugestões de RTL/TB da revisão Opus, a principal: possível pulso colado na troca de fonte da cabeça) e o teste `stand` + `kill -STOP` com servos.

## 5. Pi 4, R200 e LiDAR (2026-11-06)
Tudo em `docs/30-Medicoes/2026-11-06-raspberry-pi-4.md`.
- Pi: hostname `aracno-pi`, usuário `aracno`, só chave SSH (a do PC do Luiz), `sudo` sem senha, Wi-Fi `embarcados-IoT` (rede do lab; de casa não alcança). `ssh aracno@aracno-pi.local`.
- R200: funciona no Pi com **librealsense v1.12.1** compilada com patch (`pi/r200/build-librealsense.sh`, `librealsense-v1.12.1-aracno.patch`). Profundidade 480×360 a 60 fps com emissor ligado. Densidade baixa (~10–12 % de pixels válidos) com os parâmetros padrão: falta ajustar presets.
- Mapper M1M1: protocolo SLAMWARE em TCP 1445 (JSON + `\r\n\r\n`); formato RLE do `laser_points` **deduzido na bancada** e documentado em `pi/mapper/mapper_scan.py`. Ligado na `eth0` do Pi (netplan ignora rota/DNS do Mapper). Inclinação máx ±3° ao mapear (risco numa aranha que balança). A adoção do Mapper ainda é **proposta** (acréscimo da ADR-011); a ADR-003 (sem SLAM) continua valendo.
- Para S10: o Pi tem uma só Ethernet (ocupada pelo Mapper) → precisa de adaptador USB-Ethernet ou switch.

## 6. Como trabalhar (comandos que funcionam)
| O quê | Comando |
|---|---|
| Testes de host (C++) | `make -C firmware test` → tem de terminar em `testes ok` |
| Firmware ARM estático | `tools/cross-build.sh` (Docker `aracno-tc`, musl GCC 11.2) → `firmware/build/aracno` |
| Simular o RTL | `fpga/medula/sim.sh` (Questa FSE do Quartus 25.1: `~/altera_lite/25.1std/questa_fse`), `fpga/cam/sim.sh` |
| Gerar o `.rbf` | `fpga/build.sh ~/dev/aracno_fpga_work/<dir>` (~18 min; Quartus Prime Lite 25.1std em `~/altera_lite/25.1std/quartus`). Sai com 1 se o `hps_0.h` mudar: copie-o para `fpga/hps_0.h` (sem `\r`) e rode os testes |
| Falar com a placa | `python3 tools/uart.py run "cmd"` · `push local /home/root/x` (confere md5; até 1000 pedaços) · `boot` |
| Trocar o `.rbf` sem tirar o cartão | comprimir com `gzip -9`, `push`, `gunzip` na placa, montar `/dev/mmcblk0p1` em `/tmp/p1`, copiar como `soc_system.rbf`, `sync`, `reboot` |

## 7. Estado físico (2026-11-11)
- microSD da DE0, partição 1: `soc_system.rbf` = **S11** (md5 `1bac02c6…`), `soc_system.rbf.s09` (S09), `soc_system.rbf.orig` (**fábrica**, nunca sobrescrever).
- `/home/root/aracno` = firmware `730e16b`+ (218 604 B). `/etc/inittab` com o app `spider` da Terasic comentado (`/etc/inittab.orig` guarda o original).
- `.rbf` gerados ficam fora do git, em `~/dev/aracno_fpga_work/` do PC do Luiz (`soc_system_s11.rbf`, SHA-256 `cd7c6c92…`). Quem não tiver esse diretório regenera com `fpga/build.sh`.
- Backup do cartão original: `~/dev/aracno_backup/spider-sd-original.img` (PC do Luiz).

## 8. Armadilhas conhecidas (já custaram horas)
- **LED vermelho na SMK + DE0 toda apagada = corte do CPLD** (bateria < 5,9 V por 2 s ou > 65 W por 0,2 s). Desligar a chave da SMK e carregar a bateria. Testes de software: DE0 na fonte 5 V do jack dela, **SMK desligada**.
- **`/dev/ttyUSB0` existe mesmo com a DE0 desligada** (o FT232 é alimentado pelo USB). Placa ligada = LED9 aceso.
- A DE0 tem dois mini-USB: **UART** (do lado do Ethernet, `0403:6001`) e **USB-Blaster II** (`09fb:6810`). Só a UART dá shell.
- **Endereço sem escravo na ponte LW cai no pwm17**: todo driver lê o ID antes de escrever qualquer coisa (padrão em `cam/ov7670.cpp` e `medula/medula.cpp`).
- O PWM da Terasic só começa a rampa depois de uma escrita de `HIGH_DUR == 75000`; o ABORT só vale no fim do período.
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
1. **[LAB]** Luiz confirma visualmente o `--face-demo`; com bateria carregada e aranha suspensa: `stand` + `kill -STOP` → servos soltos em ≤ 150 ms (fecha a S11).
2. **Decisões pendentes** (Inbox): ADR-009 (rota HPS, provavelmente obsoleta), Mapper como decisão (acréscimo da ADR-011), HC-SR04 vs Mapper para distância, confirmação do professor "ROS 2 só no Pi", confirmação do Felipe na ADR-011.
3. **S10** — implementar o enlace: adaptador USB-Ethernet no Pi, IP fixo na DE0 (`eth0` existe), receptor UDP no firmware alimentando o `medula`, nó no Pi que reduz a profundidade da R200 para 160×120×8 e envia.
4. **S11 v2** — as 3 sugestões da seção "Pendente" (troca de fonte com guarda de 1 ms, TB do `follow_pend`, TB de GO/THRESH durante BUSY), e acelerar o upload (hoje 3,1 ms ponta a ponta, quase tudo cópia pela ponte LW).
5. **S06** — código da cabeça no firmware (hoje só a FPGA mexe nela via `medula`).
6. **Energia/peso** — medir consumo de Pi + R200 + Mapper juntos (> 3 A estimado) e escolher power bank; medir peso nas costas.
7. Ligar a política (S05) às observações novas (alvo da medula) — é o que resolve "pessoa vs parede".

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

Diários detalhados: `docs/50-Diario/`.
