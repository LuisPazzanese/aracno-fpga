# HANDOFF — estado final do projeto aracno-fpga (2026-12-14)

Documento para uma IA (ou pessoa) que vai continuar, consertar ou apenas entender o projeto sem ter visto as sessões anteriores. Leia nesta ordem:
[`README.md`](../README.md) → este arquivo → [`CLAUDE.md`](../CLAUDE.md) (regras) → [`Home.md`](Home.md) (mapa do vault) → [ADR-012](10-Decisoes/ADR-012-mimica-pose-no-pi.md) e [ADR-013](10-Decisoes/ADR-013-encerramento-open-source.md) → a spec em que for trabalhar.

O projeto foi **encerrado em 2026-12-14**, com a demo funcionando na aranha (testada em 2026-12-02). O repositório é público sob licença MIT ([`LICENSE`](../LICENSE)); autor: Luiz Pazzanese (Engenharia da Computação, Insper, disciplina de Sistemas Embarcados).

## 1. O projeto em 5 linhas
- Robô: **Terasic Spider** (hexápode, 18 servos MG996R) + **DE0-Nano-SoC** (Cyclone V: FPGA + ARM Cortex-A9, Linux Yocto 2015, kernel 3.13) + **Servo Motor Card (SMK)**.
- Objetivo (ADR-012, "mímica"): a aranha **copia gestos** de uma pessoa, como num espelho. Braço direito levantado → levanta a pata da frente esquerda; braço esquerdo → pata direita; aceno com a mão direita (`oi`) → acena com a pata esquerda, e com a mão esquerda (`oi_esq`) → pata direita; **dois braços levantados** → dança (`M_DANCE`). Marcha e gestos vêm da Terasic (`CSpider`); a aranha não anda na demo.
- Fica em **standby**: deitada, servos desligados, até alguém acenar (levanta em ~6 s e já acena). Sem pessoa por 15 s (`--dorme-s`) ela deita e desliga os servos de novo.
- Visão: **Raspberry Pi 4 em cima da aranha** com a **RealSense R200** (só a cor, por V4L2; USB 3.0, não liga na DE0). MediaPipe Pose Landmarker lite + **regras de gesto** (o MLP nunca foi treinado). O Pi manda o gesto por UDP (cabo, pacote `AJG1` de 12 B a 10 Hz) à DE0, que decide e move com camada de segurança e watchdog da FPGA. Sem ROS, sem LiDAR, sem reconhecimento na FPGA.
- Todo código foi escrito por IA (Claude), com revisão cruzada e testes de mutação (ADR-008); o humano decide, mede e aprova. Disciplina de Embarcados (Insper).

## 2. Arquitetura
```mermaid
flowchart LR
  R200["R200 (USB 3.0, V4L2 cor 640×480)"] --> Pi["Raspberry Pi 4 · Ubuntu 24.04<br/>pi/mimica: MediaPipe Pose + regras<br/>preview MJPEG :8080"]
  Pi -- "UDP 5600 AJG1 (gesto) · eth0 10.0.0.1" --> ARM
  ARM -- "UDP 5601 AJS1 (pose, movimento, link)" --> Pi
  subgraph DE0["DE0-Nano-SoC · eth0 10.0.0.2"]
    ARM["ARM / Linux 3.13<br/>aracno --mimica (laço 50 Hz, segurança)"]
    FPGA["FPGA<br/>20× PWM Terasic → medula (watchdog 100 ms) → pinos"]
    ARM <-->|"ponte LW 0xFF200000"| FPGA
  end
  FPGA --> Servos["18 servos (SMK)"]
```
Protocolo, movimentos e cérebro `Mimica` (regras de 1 a 9, standby, dança): [S13](20-Specs/S13-enlace-gestos-e-firmware-mimica.md). Pose e regras de gesto: [S12](20-Specs/S12-pose-e-gestos-no-pi.md) e [`pi/mimica/README.md`](../pi/mimica/README.md).

## 3. Estado por spec
No cabeçalho, S03, S05, S12, S13 e S14 estão `encerrada` (S11 `suspensa`); a coluna abaixo diz o que foi de fato provado.

| Spec | Estado final | Resumo |
|---|---|---|
| [S00](20-Specs/S00-visao.md) visão | aprovada | objetivo original e prompt mestre (a demo final é a mímica, ADR-012) |
| [S01](20-Specs/S01-dia-1-uart.md) / [S02](20-Specs/S02-toolchain-hello-world.md) | concluídas | UART, backup do SD, toolchain musl em Docker |
| [S03](20-Specs/S03-firmware-base-e-seguranca.md) firmware base e segurança | **concluída para a demo**, resto parcial | laço 50 Hz (p99 20 000 µs), segurança com acelerômetro, `PwmBank`, `Spider`, log binário. **2026-12-02: início novo sem esticar as patas** (`arm_dark` + `M_STAND` que solta um servo por vez já na pose deitada); [LAB] "o início ficou ótimo". Sensores de ambiente (distância, luz, PIR) nunca foram montados |
| [S04](20-Specs/S04-display-rosto-balao.md) rosto/balão | aprovada, **legado** | `--face-demo` ok na placa; fora da demo |
| [S05](20-Specs/S05-simulador-e-politica.md) simulador e política | encerrada, **legado** | Q-learning: política 6,6 % × FSM 5,9 %; sem visão não distingue pessoa de parede. Não usada |
| [S06](20-Specs/S06-cabeca-pan-tilt.md) cabeça pan/tilt | rascunho, não implementada | nenhum código de cabeça no firmware |
| [S08](20-Specs/S08-fpga-gpio0-display-cabeca.md) FPGA GPIO_0, display, cabeça | **legado** | SPI do display e PIOs na FPGA; `--face-demo` ok |
| [S09](20-Specs/S09-camera-ov7670.md) câmera OV7670 | **suspensa, nunca funcionou** | RTL e firmware prontos; a câmera não respondeu (3,3 V provável); substituída pela R200 |
| [S10](20-Specs/S10-enlace-pi-de0.md) enlace de profundidade | substituída | pela S13 (ADR-012) |
| [S11](20-Specs/S11-medula-fpga.md) medula | **em uso só o watchdog** | `.rbf` S11 no cartão; watchdog cortou em 101 ms (`--medula-wd`), 0 divergências no teste da visão. Falta o teste `stand` + `kill -STOP` com servos |
| [S12](20-Specs/S12-pose-e-gestos-no-pi.md) pose e gestos no Pi | aprovada, **com regras** | **6,5–8,5 fps** com pessoa a 640×480; 1 pessoa = 8,2 fps e 2–3 pessoas = 4,0 fps. Sessão **s1 (luiz)** gravada; falta s2, então o MLP não foi treinado e a demo usa `--classifier rules` |
| [S13](20-Specs/S13-enlace-gestos-e-firmware-mimica.md) enlace e firmware de mímica | aprovada, **[LAB] observado** | espelho, aceno, link perdido → `M_LOWER_LF` em 0,95 s, AJS1 no Pi (reação ~240 ms); mímica rápida (RAISE 2,0 s, WAVE 3,7 s, LOWER 2,0 s), standby, aceno com lado, dança (Opus APROVADO); 15 min com câmera sem queda |
| [S14](20-Specs/S14-montagem-minima-e-demo.md) montagem e demo | encerrada; vídeo publicado (<https://youtu.be/i5KNog_xmvk>); falta o critério [LAB] de `get_throttled` (ver §7) | suporte impresso com furos a 62,5 mm; Pi + R200 + power bank a bordo; roteiro funcionou ao vivo ("funcionou! acenou com as duas patas", Luiz, 2026-12-02) |

## 4. O que está na placa, no Pi e no cartão
- **microSD da DE0**, partição 1: `soc_system.rbf` = **S11** (md5 `1bac02c6…`), `soc_system.rbf.s09` (S09), `soc_system.rbf.orig` (**fábrica**, nunca sobrescrever).
- **`/home/root/aracno`** = firmware **`0e2a49b`** (234 988 B, md5 `fb1184e4…`, push conferido na S13; dança, aceno com lado, standby, `--costas`). O Pi roda o código atual de `pi/mimica` (`d5f1a83` só acrescentou nomes de status). `/etc/inittab` tem o app `spider` da Terasic comentado (`/etc/inittab.orig` guarda o original); **nada inicia sozinho no boot**: o `aracno` é lançado à mão pela UART.
- **DE0** em `10.0.0.2` fixo (`tools/board-net.sh persist`; o `interfaces` original ficou em `/etc/network/interfaces.orig`).
- **Pi**: hostname `aracno-pi`, usuário `aracno`, só chave SSH, `sudo` sem senha, Wi-Fi `embarcados-IoT` (rede do lab). Código em `~/mimica` (`pi/mimica/deploy.sh`), ambiente em `~/mimica-venv` (mediapipe 0.10.18, opencv-contrib 4.10.0, numpy 1.26.4; `~/mimica/install.sh`), modelo `~/mimica/models/pose_landmarker_lite.task`. `eth0` fixa em `10.0.0.1/24` (`/etc/netplan/60-eth0-de0.yaml`); a internet segue pelo Wi-Fi. Medições de 2026-11-06 em [`30-Medicoes/2026-11-06-raspberry-pi-4.md`](30-Medicoes/2026-11-06-raspberry-pi-4.md).
- **R200**: a cor sai por V4L2 sem SDK (`/dev/video4`, YUYV 640×480; `camera.py` acha o nó pelo `v4l2-ctl`). Na aranha ela fica de ponta-cabeça no suporte, por isso `--rotate 180`.
- **No PC do Luiz (fora do git)**: `.rbf` gerados em `~/dev/aracno_fpga_work/` (`soc_system_s11.rbf`, SHA-256 `cd7c6c92…`; quem não tiver regenera com `fpga/build.sh`) e backup do cartão original em `~/dev/aracno_backup/spider-sd-original.img`.

## 5. Comandos que funcionam
| O quê | Comando |
|---|---|
| Testes de host (C++) | `make -C firmware test` → termina em `testes ok` |
| Firmware ARM estático | `tools/cross-build.sh` (Docker `aracno-tc`, musl GCC 11.2) → `firmware/build/aracno` |
| Testes do Pi (no PC) | `cd pi/mimica && python3.12 -m venv .venv && .venv/bin/pip install -r requirements-pc.txt && .venv/bin/python -m unittest discover -s tests` (Python 3.12: o 3.14 não tem wheel de `numpy<2`) |
| Simular o RTL | `fpga/medula/sim.sh` (Questa FSE do Quartus 25.1: `~/altera_lite/25.1std/questa_fse`) |
| Gerar o `.rbf` | `fpga/build.sh ~/dev/aracno_fpga_work/<dir>` (~18 min; Quartus Prime Lite 25.1std em `~/altera_lite/25.1std/quartus`). Precisa do CD da Terasic em `TERASIC_CD` (`fpga/README.md`). Sai com 1 se o `hps_0.h` mudar: copie-o para `fpga/hps_0.h` (sem `\r`) e rode os testes |
| Falar com a placa | `python3 tools/uart.py run "cmd"` · `push local /home/root/x` (confere md5) · `boot`; ou `screen /dev/ttyUSB0 115200` |
| Trocar o `.rbf` sem tirar o cartão | `gzip -9`, `push`, `gunzip` na placa, montar `/dev/mmcblk0p1` em `/tmp/p1`, copiar como `soc_system.rbf`, `sync`, `reboot` |
| Levar o código ao Pi | `pi/mimica/deploy.sh` (PC); `ssh aracno-pi '~/mimica/install.sh'` (uma vez) |
| **Demo, lado do Pi** | `ssh aracno-pi` → `~/mimica-venv/bin/python ~/mimica/run.py --preview 8080 --rotate 180` (preview em `http://aracno-pi.local:8080`) |
| **Demo, lado da DE0** (UART) | `cd /home/root && ./aracno --mimica --sensors 0x20 --speed 30` (`--apoio 1..3` balanço, `--dorme-s N` standby, `--costas` câmera atrás) |
| Sem câmera | `./aracno --demo dancar --sensors 0x20 --speed 30` na DE0; ou `python3 pi/mimica/tools/gesture_send.py --de0 10.0.0.2 oi:4 neutro:10 danca:3` (também `sem_pessoa:N`, `braco_dir`, `braco_esq`, `oi_esq`) |
| Gravar gestos | `~/mimica-venv/bin/python ~/mimica/record.py --session s2 --person luiz --label oi --seconds 60 --rotate 180` (conferir o enquadramento antes: README do `pi/mimica`) |

## 6. Armadilhas conhecidas (já custaram horas)
- **LED vermelho na SMK + DE0 toda apagada = corte do CPLD** (bateria < 5,9 V por 2 s ou > 65 W por 0,2 s). Desligar a chave da SMK e carregar a bateria. Testes de software: DE0 na fonte 5 V do jack dela, **SMK desligada**.
- **O Pi tem de ter fonte própria.** Em 2026-11-25, com o Pi alimentado pela aranha, o corte da SMK ao iniciar `--mimica` derrubou DE0 **e** Pi juntos. Antes de qualquer teste com servos: bateria cheia e Pi num power bank ou na fonte dele.
- **Bateria:** 2026-11-25 uma bateria fez o roteiro uma vez e cortou nas 2 rodadas seguintes; em 2026-12-02, num único dia de testes, **3 baterias** descarregaram (relato do Luiz). Para a demo: bateria **recém-carregada** e poucas rodadas por carga.
- **A SMK corta segurando uma pata no ar com os joelhos das outras a 45°** (2026-12-02, mímica rápida, `M_RAISE_LF` com a LF no alto ~0,8 s; `[INFERÊNCIA]` > 65 W). Correção que ficou: `LEAN_BASE 55` (corpo mais baixo com a pata no ar); depois disso a pata foi segurada 4,6 s sem corte.
- **`--pessoas N` com N > 1 derruba o fps do Pi pela metade** (8,2 → 4,0 fps). O padrão é 1.
- **O `aracno` não inicia sozinho no boot da DE0:** depois de ligar, é preciso dar o comando pela UART. Sem ele a aranha fica parada e segura.
- **Mexer na UART durante o boot para a DE0 no prompt do U-Boot** (`SOCFPGA_CYCLONE5 #`). Esperar ~40 s depois de ligar antes de usar o `uart.py`, ou mandar `boot` para seguir.
- **`/dev/ttyUSB0` existe mesmo com a DE0 desligada** (o FT232 é alimentado pelo USB). Placa ligada = LED9 aceso.
- A DE0 tem dois mini-USB: **UART** (do lado do Ethernet, `0403:6001`) e **USB-Blaster II** (`09fb:6810`). Só a UART dá shell.
- **Endereço sem escravo na ponte LW cai no pwm17**: todo driver lê o ID antes de escrever qualquer coisa (padrão em `cam/ov7670.cpp` e `medula/medula.cpp`).
- O PWM da Terasic só começa a rampa depois de uma escrita de `HIGH_DUR == 75000` (o `high_dur_temp` pula para 0° nessa hora); o ABORT só vale no fim do período, e a rampa continua com ABORT=1. Desde 2026-12-02 o firmware arma assim **com a saída desligada** (`PwmBank::arm_dark`) e solta um servo por vez já na pose deitada: as patas não esticam mais no início (S03).
- `/dev/watchdog` do Linux **reinicia o SoC** ao abrir (`00-Inbox/watchdog-dw-wdt-reinicia.md`); por isso o watchdog de servos foi para a FPGA (S11).
- Leitor de microSD do PC: só `udisksctl unmount`, **nunca `power-off`**. Cartão defeituoso trava o leitor; só volta com reboot do PC.
- BusyBox 1.20: sem `od -A`, sem `devmem`. A UART mistura mensagens `dwc2 … Overcurrent` do kernel: filtrar.
- R200 só USB 3.0; a DE0 só tem USB 2.0 e o kernel não tem V4L2 (testado: nenhuma enumeração).
- `vcgencmd get_throttled` no Pi chegou a `0x50000`/`0x50005` (subtensão) em 2026-11-25 e 2026-12-02: confira fonte e cabo do power bank; subtensão derruba o fps.
- O `run.py` mostra `DE0: --` se o status tem mais de 1,5 s; antes disso mostrava o último valor e escondia que a DE0 tinha reiniciado.

## 7. Pendências honestas
Nada abaixo bloqueia a demo; é o que **não** foi feito ou não foi provado.
- **Sessão s2 e treino do MLP (S12):** só existe a s1 (luiz). A demo usa as regras; o critério de acurácia ≥ 0,90 em sessão não vista nunca foi medido. `pi/mimica/train.py` está pronto.
- **Vídeo da demo (S14):** publicado no YouTube (<https://youtu.be/i5KNog_xmvk>), sem arquivo local nem sha256 no repo.
- **Critérios [LAB] da S14 sem registro:** `get_throttled = 0x0` no Pi com tudo a bordo e `run.py` rodando (em 2026-12-02 deu `0x50000`/`0x50005`), e a frente da aranha confirmada com `./aracno --demo walk 2 --sensors 0x20` (o suporte foi montado supondo a frente do lado do RJ45/UART).
- **`--costas` (câmera atrás):** única tentativa em 2026-12-02 terminou em queda de energia durante o `M_WAVE_LF`, antes do balanço e do corpo baixo; não foi repetida na aranha. Passou nos testes de host e na revisão Opus.
- **Dança (`M_DANCE`, gesto `danca`):** aprovada na revisão Opus e testada uma vez ao vivo com a câmera (relato do Luiz); a S13 não tem log dessa rodada, e o `--demo dancar` não foi repetido.
- **Baixada cortada pela segurança:** se a segurança cortar o `M_SLEEP_POSE`/`M_LOWER_*` depois de um aceno, o `inflight_` só acompanha os movimentos de levantar e a pata pode ficar no ar até o próximo gesto (S13, "Pendente"). Correção proposta: acompanhar também as baixadas.
- **Watchdog com servos (S11):** teste `stand` + `kill -STOP` do `aracno` nunca foi feito; o teste sem servos (`--medula-wd`, 101 ms) está na S11. Sugestões de RTL da revisão Opus (pulso colado na troca de fonte da cabeça) também ficaram.
- **S03:** um abort durante o `fold_pose` seguido de `wake()` religa também os servos ainda não soltos (sugestão do Opus, não aplicada); sensores de ambiente nunca montados.
- **Latência oi → aceno ao vivo** com a câmera não foi medida (esperado ~1 s de detecção + ~6 s de boot + 2 s de subida).
- **ADR-012:** Felipe e o professor não confirmaram o pivô para a mímica.

## 8. Histórico resumido
| Data | Marco |
|---|---|
| 2026-10-22 | estrutura do repo/vault, dia 1 na UART, backup do SD, toolchain, S03 na placa |
| 2026-10-28/29 | display na FPGA (S08); câmera OV7670 (S09) pronta no PC, mas o lab parou por corte da SMK |
| 2026-10-30 | R200/PS3 Eye não funcionam na DE0 → proposta Pi + ROS + reconhecimento na FPGA (ADR-011) |
| 2026-11-06 | Pi 4 na rede, R200 com profundidade no Pi, LiDAR lido; plano S11 |
| 2026-11-09/11 | S11 implementada, revisada, testada na placa (0 divergências, watchdog 101 ms); repo renomeado para `aracno-fpga` |
| 2026-11-25 | pivô "mímica" (ADR-012): S12–S14, `pi/mimica` no Pi, firmware `--mimica` revisado; 1ª aranha copiando no chão; a bateria acabou |
| 2026-12-02 | boot sem esticar as patas; transferência de peso (7–9 s) → mímica rápida (2 s) com balanço; standby; aceno com lado; dança; suporte a 62,5 mm; mímica ao vivo com a câmera |
| 2026-12-14 | encerramento: nome antigo removido, LiDAR/SDK da R200/simulador de equilíbrio removidos, código da Terasic reduzido a 4 arquivos, MIT, README novo (ADR-013) |

Diários detalhados: [`50-Diario/`](50-Diario/) (em especial [2026-12-02](50-Diario/2026-12-02-mimica-rapida-standby-danca.md) e [2026-12-14](50-Diario/2026-12-14-encerramento.md)).

## 9. Regras do processo (resumo do CLAUDE.md e ADR-008)
- Fluxo: Inbox → spec → plano → **humano aprova** → implementar → testes/build → revisão → commit → diário.
- Papéis: um modelo planeja e aprova o plano, **Sonnet** escreve (subagente `task`), **Opus** revisa (agente `reviewer`, critérios em `.claude/agents/reviewer-seguranca.md`). Nada de servos/segurança/FPGA é commitado sem APROVADO do revisor.
- Todo RTL tem testbench com **mutações** (erros plantados que o teste tem de pegar).
- Nunca marcar critério [LAB] como verificado sem log/foto do humano.
- `docs/10-Decisoes/` só muda com aprovação explícita do autor.
- C++11, sem exceções/RTTI, sem alocação no laço, binário estático. Português em tudo. Citar fonte; o resto é `[INFERÊNCIA]`.
