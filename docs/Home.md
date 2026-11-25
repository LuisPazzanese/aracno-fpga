# aracno-fpga — mapa

Aranha Terasic Spider + DE0-Nano-SoC, IA de decisão, demo de mímica. Sem troca de Linux na DE0, sem voz, sem SLAM, sem LiDAR. Visão: Raspberry Pi 4 + RealSense R200; pose + classificador de gestos no Pi; a DE0 recebe o gesto por UDP, decide e move (ADR-012). A FPGA faz PWM, cabeça e watchdog de servos (S11).

## Como usar este vault
1. Ideia nova → nota em [[00-Inbox]] (texto livre).
2. A IA transforma em spec (`/spec`) em [[20-Specs]].
3. Decisão de arquitetura → ADR em [[10-Decisoes]] (só humano aprova).
4. Medição no lab → CSV + nota em [[30-Medicoes]].
5. Fim de sessão de IA → nota em [[50-Diario]].

## Estado atual
- **Passagem de bastão (comece aqui): [[HANDOFF]]**
- Hardware identificado: [[40-Fontes/hardware]] · Pi/R200/LiDAR: [[30-Medicoes/2026-11-06-raspberry-pi-4]]
- Visão e prompt mestre: [[20-Specs/S00-visao]]
- Dia 1 e toolchain: [[20-Specs/S01-dia-1-uart]] ✅ · [[20-Specs/S02-toolchain-hello-world]] ✅ · [[30-Medicoes/dia-1]]
- Último marco: [[20-Specs/S11-medula-fpga]] testada na placa (0 divergências, watchdog 101 ms) — [[50-Diario/2026-11-11-pi-r200-lidar-medula]]
- Pivô atual: **mímica** ([[10-Decisoes/ADR-012-mimica-pose-no-pi]]) — a aranha copia braço levantado e aceno vistos pela R200 no Pi
- Próximo passo humano: gravar os gestos (S12), cabo Ethernet Pi↔DE0, teste no chão da S13, power bank e suporte da R200 (S14); confirmar ADR-012 com Felipe e professor ([[Compras]])
- Próximo passo IA: [[20-Specs/S12-pose-e-gestos-no-pi]] (pose e gestos no Pi) e [[20-Specs/S13-enlace-gestos-e-firmware-mimica]] (enlace e firmware de mímica)

## Specs
- [[20-Specs/S00-visao]] · [[20-Specs/S01-dia-1-uart]] · [[20-Specs/S02-toolchain-hello-world]]
- [[20-Specs/S03-firmware-base-e-seguranca]] (em andamento) · [[20-Specs/S04-display-rosto-balao]] (aprovada) · [[20-Specs/S05-simulador-e-politica]] (em andamento) · [[20-Specs/S06-cabeca-pan-tilt]] (rascunho)
- [[20-Specs/S08-fpga-gpio0-display-cabeca]] · [[20-Specs/S09-camera-ov7670]] (suspensa) · [[20-Specs/S10-enlace-pi-de0]] (substituída) · [[20-Specs/S11-medula-fpga]] (suspensa)
- [[20-Specs/S12-pose-e-gestos-no-pi]] (aprovada) · [[20-Specs/S13-enlace-gestos-e-firmware-mimica]] (aprovada) · [[20-Specs/S14-montagem-minima-e-demo]] (aprovada)

## Decisões
- [[10-Decisoes/ADR-001-sem-placa-companheira]]
- [[10-Decisoes/ADR-002-sem-fala-display-com-texto]]
- [[10-Decisoes/ADR-003-sem-camera-sem-geolocalizacao]]
- [[10-Decisoes/ADR-004-marcha-terasic-ia-decide]]
- [[10-Decisoes/ADR-005-politica-treinada-no-pc]]
- [[10-Decisoes/ADR-006-barramento-decidido-no-dia-1]]
- [[10-Decisoes/ADR-007-cabeca-pan-tilt]]
- [[10-Decisoes/ADR-008-papeis-dos-modelos]]
- [[10-Decisoes/ADR-010-camera-na-fpga]]
- [[10-Decisoes/ADR-011-pi-ros-visao-na-fpga]]
- [[10-Decisoes/ADR-012-mimica-pose-no-pi]]

## Fontes
- [[40-Fontes/hardware]] · [[40-Fontes/fontes-externas]]
- Manuais em texto: [[40-Fontes/spider-user-manual]] · [[40-Fontes/spider-programming-guide]] · [[40-Fontes/smk-servo-motor-card-manual]] · [[40-Fontes/de0-nano-soc-user-manual]]
