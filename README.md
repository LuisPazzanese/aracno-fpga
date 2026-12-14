# aracno-fpga

Uma aranha robô que copia os gestos de uma pessoa. Uma câmera a vê, e a aranha faz o espelho: você levanta o braço direito e ela levanta a pata da frente esquerda; você acena com uma mão e ela acena com a pata do outro lado; você levanta os dois braços e ela dança. Sem ninguém por perto ela deita, desliga os servos e dorme até alguém acenar.

O robô é o hexápode **Terasic Spider** (18 servos) controlado por uma **DE0-Nano-SoC** (FPGA + ARM). A visão fica num **Raspberry Pi 4** em cima da aranha.

**Vídeo da demo:** <https://youtu.be/i5KNog_xmvk>

## Como funciona

```mermaid
flowchart LR
  R200["RealSense R200<br/>(câmera, só a cor)"] -->|USB| Pi["Raspberry Pi 4<br/>pose + regras de gesto"]
  Pi -->|"UDP pelo cabo Ethernet<br/>12 bytes, 10 Hz"| ARM["DE0: ARM<br/>cérebro + segurança"]
  ARM -->|ponte ARM-FPGA| FPGA["DE0: FPGA<br/>PWM + watchdog"]
  FPGA --> Servos["18 servos"]
```

1. **Pose no Pi:** o MediaPipe Pose Landmarker (versão lite) acha 33 pontos do corpo na imagem, a ~6–8 quadros por segundo.
2. **Gestos:** regras simples sobre os pontos dizem se há braço levantado, aceno com a mão direita ou esquerda, ou os dois braços levantados (dança).
3. **Pacote:** o Pi manda à DE0 um pacote UDP de 12 bytes (gesto, confiança, "vejo alguém") a 10 Hz; a DE0 responde com um status de 12 bytes.
4. **Cérebro (ARM, C++):** copia como espelho; só aceita um gesto depois de 3 pacotes iguais seguidos (debounce); vai dormir depois de 15 s sem pessoa; antes de levantar uma pata, desloca o peso do corpo para as outras cinco (cerca de 2 s para levantar, 3,7 s para acenar).
5. **FPGA:** gera os 18 sinais PWM dos servos e solta todos se o ARM travar por 100 ms.
6. **Segurança:** o acelerômetro detecta tombo e o laço de controle (50 Hz) para os movimentos.

## Hardware

- Terasic Spider (hexápode, 18 servos) com **DE0-Nano-SoC**, **Servo Motor Card** (SMK) e a bateria da própria aranha;
- Raspberry Pi 4 com fonte própria (power bank ≥ 5 V/3 A);
- RealSense R200 (usamos só a imagem colorida, por V4L2);
- cabo Ethernet curto entre o Pi e a DE0 (Pi `10.0.0.1`, DE0 `10.0.0.2`);
- suporte da câmera impresso em 3D: [`pi/mimica/suporte_r200.stl`](pi/mimica/suporte_r200.stl) (fonte OpenSCAD ao lado).

Lista de compras e achados do lab: [`docs/Compras.md`](docs/Compras.md).

## Rodar a demo

1. Ligue a aranha (SMK) com a **bateria cheia** e o Pi na fonte dele. Espere uns **40 s** do boot da DE0 antes de usar a UART.
2. No PC, abra o Pi e ligue a visão:
   ```sh
   ssh aracno-pi
   ~/mimica-venv/bin/python ~/mimica/run.py --preview 8080 --rotate 180
   ```
   O preview (câmera + esqueleto + gesto) fica em <http://aracno-pi.local:8080>.
3. Na UART da DE0 use `screen /dev/ttyUSB0 115200` (o `python3 tools/uart.py run "..."` desiste após 20 s e deixa o programa rodando sem Ctrl-C):
   ```sh
   cd /home/root && ./aracno --mimica --sensors 0x20 --speed 30
   ```
4. Sem câmera, dá para testar com a aranha sozinha ou com gestos de mentira:
   ```sh
   ./aracno --demo dancar --sensors 0x20 --speed 30        # na DE0: levanta e dança
   python3 pi/mimica/tools/gesture_send.py --de0 10.0.0.2 oi:4 neutro:10 danca:3   # no Pi ou no PC
   ```

**O que esperar:** a aranha começa deitada, com os servos desligados. Acene com a mão direita para a câmera: em uns 7–9 s (cerca de 1 s para ela ver o aceno, 6 s de boot e 2 s para levantar) ela acena de volta. Depois copia seus braços, acena e dança. Com 15 s sem ninguém no quadro, deita e dorme de novo.

**Três avisos:**
- bateria cheia: com bateria fraca a SMK corta a energia (LED **WARN** vermelho, DE0 apagada);
- o Pi precisa de fonte própria; se ele ficar na energia da aranha, cai junto com ela;
- o programa não sobe sozinho no boot: dê o comando do passo 3 depois que a DE0 terminar de iniciar.

## Compilar

- **Firmware (ARM):** `tools/cross-build.sh` (Docker; gera `firmware/build/aracno`) e `make -C firmware test` (testes no PC). O binário vai para a DE0 com `python3 tools/uart.py push firmware/build/aracno /home/root/aracno`.
- **Pi:** `pi/mimica/deploy.sh` copia o código do PC para o Pi; no Pi, `~/mimica/install.sh` monta o ambiente (uma vez). Testes no PC:
  ```sh
  cd pi/mimica && python3.12 -m venv .venv && .venv/bin/pip install -r requirements-pc.txt
  .venv/bin/python -m unittest discover -s tests
  ```
  (Python 3.12: `numpy<2` e `scikit-learn==1.5.2` não têm pacote pronto para o 3.14.)
- **FPGA:** `fpga/build.sh` gera o `soc_system.rbf` (~18 min, Quartus Prime Lite 25.1). O `.rbf` pronto já está no cartão da DE0. O build parte do projeto original da Terasic: baixe o CD do DE0-Nano-SoC Spider no site deles e aponte `TERASIC_CD` para a pasta `Program/DE0_NANO_SOC_SPIDER` dentro dele (veja `fpga/README.md`).

## Mapa do repositório

| Pasta | O que tem |
|---|---|
| `firmware/` | C++ do ARM da DE0: laço de 50 Hz, cérebro `Mimica`, segurança, movimentos, PWM |
| `fpga/` | Projeto Quartus/Verilog: PWM da Terasic + bloco `medula` (watchdog) |
| `pi/mimica/` | Código do Pi: câmera, pose, regras de gesto, envio UDP, preview, suporte 3D |
| `tests/` | Testes do firmware que rodam no PC |
| `tools/` | Compilação cruzada, UART, rede da DE0, conversão de logs |
| `docs/` | Cofre do Obsidian: [`Home.md`](docs/Home.md), specs, decisões (ADRs), medições, diário; para continuar o projeto leia [`docs/HANDOFF.md`](docs/HANDOFF.md) |
| `sim/` | Simulador e treino de uma política (legado) |
| `CLAUDE.md`, `.claude/` | Regras e agentes usados pela IA que escreveu o código |

## O que é legado

Compila e foi testado, mas **não faz parte da demo**:
- política aprendida por Q-learning (`sim/`, `--policy`);
- rosto no display da aranha (`--face-demo`, `tools/face`);
- câmera OV7670 ligada à FPGA (`fpga/cam`): nunca funcionou;
- visão dentro da FPGA: do bloco `medula` só o watchdog está em uso.

## Como foi feito

Todo o código foi escrito por IA (Claude), com revisão cruzada entre modelos e testes de mutação (erros plantados que os testes têm de pegar).
O humano decide, mede no laboratório e aprova; nada de servo ou segurança entra sem revisão.
As regras estão em [`CLAUDE.md`](CLAUDE.md), as decisões em [`docs/10-Decisoes/`](docs/10-Decisoes/) e a evidência de laboratório nas specs em [`docs/20-Specs/`](docs/20-Specs/).

## Licença e créditos

- Código deste repositório: MIT ([`LICENSE`](LICENSE)).
- Material da Terasic (4 arquivos de código, manuais e esquemático), só como referência: tudo listado em [`NOTICE.md`](docs/40-Fontes/terasic/NOTICE.md), **fora da licença MIT** e de propriedade dela.
- Modelo de pose: MediaPipe (Apache 2.0). Fonte do rosto: Liberation Mono (SIL OFL).
- Autor: Luiz Pazzanese, Engenharia da Computação, Insper, disciplina de Sistemas Embarcados.
