---
data: 2026-10-30 a 2026-11-11
modelo: opus (orquestrador); fable (plano e crítica CriticaFable); sonnet (escrita: PassoS10, PassoS11, PassoRTL, PassoModelo, PassoLaco, PassoBuild, CorrecaoS11, FixUartPush); opus (revisão: RevisaoS11, RevisaoPasso5)
specs: [[20-Specs/S09-camera-ov7670]], [[20-Specs/S10-enlace-pi-de0]], [[20-Specs/S11-medula-fpga]]
---
# Sessões 2026-10-30 → 2026-11-11 — da R200 ao "medula" testado na placa

## Feito
- **Câmeras na DE0 (2026-10-30):** a OV7670 não respondeu (`SCCB: barramento preso`, VSYNC parado → provável falta de 3,3 V). A R200 não enumera na DE0 (só USB 3.0; datasheet §6.1). A PS3 Eye enumerou e caiu ("port 1 disabled by hub (EMI?)", `error -71`). O kernel 3.13 não tem V4L2 (`# CONFIG_MEDIA_SUPPORT is not set`). Conclusão: visão fora da DE0.
- **Mudança de arquitetura (professor):** Pi 4 em cima da aranha + R200 + ROS 2; reconhecimento na FPGA. ADR-011 proposta (`69be765`) e depois aceita (`fb70a59`). S09 suspensa.
- **Pi 4 (2026-11-06):** o 1º microSD estava com defeito (Pi não subia na rede; `mmc0: error -110` no leitor do PC). Regravado num SanDisk 32 GB com Ubuntu Server 24.04.5; `aracno-pi.local` no Wi-Fi do lab, SSH por chave.
- **R200 no Pi:** `uvcvideo` do kernel 6.8 enumera sem patch, mas profundidade vazia sem o SDK (emissor desligado). librealsense v1.12.1 compilada com includes para GCC 13 + patch ignorando nós de metadados → profundidade a 60 fps com laser (`ef304e7`).
- **LiDAR do professor:** identificado como SLAMTEC Mapper **M1M1** pela API web (`/service/system/product`). Protocolo TCP 1445 e RLE do scan deduzidos; varredura lida do PC e do Pi (`143c3f0`, `edb8167`).
- **Uso da FPGA:** escolhidos A (cabeça segue a pessoa) + B (reflexo de susto) + E (watchdog de servos), entrada = profundidade da R200. Plano `medula-fpga` criticado por Fable em 3 rodadas (16 + 6 bloqueios corrigidos → APROVADO) e aprovado pelo Luiz.
- **Papéis dos modelos (ADR-008 aceita):** Fable aprova o plano, Sonnet escreve, Opus revisa. `task.agentModelOverrides` configurado.
- **S11 implementada (2026-11-09):** specs S10/S11, RTL + TB + mutações, modelo/driver/testes de host, integração no topo + SDC + build, watchdog no laço e modos de bancada. Revisão Opus: REPROVADO (`--hz 10` dispararia o watchdog de 100 ms) → `--hz` 20..200 → APROVADO; passo 5 APROVADO. Commits `e9c5fe9`, `7c8bf1f`, `2751e50`, `730e16b`.
- **S11 na placa (2026-11-11):** `.rbf` instalado pela UART sem tirar o cartão; `--medula-test` 0 divergências (hw 385 µs, ARM 343–540 µs), `--medula-wd` 101 ms, `--face-demo` ok (`2cd0ac7`).
- **Repo:** renomeado para `LuisPazzanese/aracno-fpga`, privado (`075bc51`); Felipe convidado.

## Verificado
- `fpga/medula/sim.sh` → TB OK, LATENCY 19 285; 5 mutações pegas. `make -C firmware test` → `qsys: 30 endereços`, `medula: 0 falhas`, `testes ok`. Cross-build ok.
- Build S11: 12 354/15 880 ALMs, 101/270 M10K, slack do medula +8,892/+0,236 ns, pinos idênticos ao S09.
- Placa: ver S11 → Evidência [LAB].

## Pendente para humano
- [LAB] Confirmar visualmente o `--face-demo` com a S11.
- [LAB] Bateria carregada + aranha suspensa: `stand` + `kill -STOP` → servos soltos em ≤ 150 ms.
- Felipe: tornar privado/arquivar o repositório antigo do Felipe (público, com código da Terasic) e confirmar a ADR-011.
- Professor: confirmar "ROS 2 só no Pi".
- Comprar: adaptador USB-Ethernet (ou switch) para o Pi; power bank USB-C ≥ 3 A.

## Aprendido
- `tools/uart.py push` juntava os pedaços com `push.0*` → arquivos com mais de 100 pedaços (> 675 000 B) chegavam truncados. Corrigido (`e01ba9e`). Com isso, um `.rbf` comprimido (~750 kB) vai pela UART em ~6 min.
- Rotas de dados na DE0: tudo que é novo na FPGA tem de ler um ID antes de escrever (endereço sem escravo vira pwm17).
- Revisão em contexto limpo pega o que o autor não vê: interação entre `--hz` e o timeout do watchdog; subtração sem sinal no reflexo; troca de fonte PWM no meio de um pulso.
- Um subagente pode perder a autenticação ("No API key for provider") ao ser retomado; abrir um subagente novo resolve.
