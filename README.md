# aracno-fpga

Aranha robótica autônoma com "cabeça humana": Terasic Spider (hexápode, 18× MG996R) controlado por uma DE0-Nano-SoC, com cabeça pan/tilt, display com rosto e balão de texto e uma política de decisão treinada no PC e executada em C++ no ARM da placa. Visão: Raspberry Pi 4 + RealSense R200 em cima da aranha (ROS 2 só no Pi); o reconhecimento roda na FPGA (bloco `medula`).

> **Vai continuar o projeto (pessoa ou IA)? Comece por [`docs/HANDOFF.md`](docs/HANDOFF.md)**: estado atual, comandos, armadilhas e próximos passos.

Projeto de Luiz e Felipe (Engenharia da Computação). Todo o código é escrito por IA; os autores decidem, medem no laboratório e revisam.

## Como navegar
- `docs/` — vault Obsidian: abra esta pasta no Obsidian. Comece por `docs/Home.md`.
- `CLAUDE.md` — regras que a IA lê em toda sessão.
- `firmware/` — C++ do HPS (extensão do app `spider` da Terasic).
- `fpga/` — projeto Quartus (S08 display/cabeça, S09 câmera suspensa, S11 `medula`) e `build.sh` reprodutível.
- `pi/` — Raspberry Pi 4: R200 (librealsense v1.12.1 com patch) e leitor do LiDAR SLAMTEC Mapper.
- `sim/` — simulador 2D e treino da política.
- `tools/` — toolchain cross (Docker), scripts de flash e de logs.
- `tests/` — testes de host que rodam no PC.

## Build rápido
```sh
tools/cross-build.sh         # docker build + make; imprime `file firmware/build/aracno`
make -C firmware test        # testes de host no PC
fpga/medula/sim.sh           # simulação do bloco medula (Questa FSE)
fpga/build.sh ~/dev/aracno_fpga_work/build   # gera o soc_system.rbf (~18 min, Quartus Prime Lite 25.1std)
```
