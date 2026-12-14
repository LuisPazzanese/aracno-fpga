# aracno-fpga — mapa

Aranha Terasic Spider + DE0-Nano-SoC que copia os gestos de uma pessoa (demo de mímica). Sem troca de Linux na DE0, sem voz, sem SLAM, sem LiDAR. Visão: Raspberry Pi 4 + RealSense R200; pose + classificador de gestos no Pi; a DE0 recebe o gesto por UDP, decide e move (ADR-012). A FPGA faz PWM e o watchdog de servos (S11).

## Como usar este vault
1. Ideia nova → nota em [[00-Inbox]] (texto livre).
2. A IA transforma em spec (`/spec`) em [[20-Specs]].
3. Decisão de arquitetura → ADR em [[10-Decisoes]] (só humano aprova).
4. Medição no lab → CSV + nota em [[30-Medicoes]].
5. Fim de sessão de IA → nota em [[50-Diario]].

## Estado atual
- **Projeto encerrado em 2026-12-14. Comece pelo `README.md` da raiz e pelo [[HANDOFF]]** (estado final, comandos, armadilhas, pendências). Encerramento: [[10-Decisoes/ADR-013-encerramento-open-source]] · [[50-Diario/2026-12-14-encerramento]]
- Demo final: a aranha copia gestos vistos pela R200 no Pi (braço levantado, aceno com cada mão, dois braços = dança), dorme até o "oi" e deita sem pessoa por 15 s — [[10-Decisoes/ADR-012-mimica-pose-no-pi]] · [[50-Diario/2026-12-02-mimica-rapida-standby-danca]]
- Vídeo da demo: <https://youtu.be/i5KNog_xmvk>. Falta o critério [LAB] de `get_throttled = 0x0` da [[20-Specs/S14-montagem-minima-e-demo]] (deu `0x50000`/`0x50005` em 2026-12-02); pendências honestas no [[HANDOFF]] §7
- Hardware identificado: [[40-Fontes/hardware]] · Pi e R200: [[30-Medicoes/2026-11-06-raspberry-pi-4]]
- Visão e prompt mestre: [[20-Specs/S00-visao]] · Dia 1 e toolchain: [[20-Specs/S01-dia-1-uart]] ✅ · [[20-Specs/S02-toolchain-hello-world]] ✅ · [[30-Medicoes/dia-1]]

## Specs (status final)
S03, S05, S12, S13 e S14 estão `encerrada` no cabeçalho; o que foi de fato provado está nesta lista e na tabela do [[HANDOFF]] §3.
- Demo final: [[20-Specs/S12-pose-e-gestos-no-pi]] (aprovada; regras, MLP não treinado) · [[20-Specs/S13-enlace-gestos-e-firmware-mimica]] (aprovada, [LAB] observado) · [[20-Specs/S14-montagem-minima-e-demo]] (aprovada; falta o vídeo e o critério [LAB] de `get_throttled`, ver [[HANDOFF]] §7) · [[20-Specs/S11-medula-fpga]] (só o watchdog em uso)
- Base: [[20-Specs/S00-visao]] · [[20-Specs/S01-dia-1-uart]] (concluída) · [[20-Specs/S02-toolchain-hello-world]] (concluída) · [[20-Specs/S03-firmware-base-e-seguranca]] (concluída para a demo, início sem esticar as patas em 2026-12-02)
- Legado, fora da demo: [[20-Specs/S04-display-rosto-balao]] · [[20-Specs/S05-simulador-e-politica]] (encerrada) · [[20-Specs/S06-cabeca-pan-tilt]] (rascunho, não implementada) · [[20-Specs/S08-fpga-gpio0-display-cabeca]] · [[20-Specs/S09-camera-ov7670]] (suspensa, nunca funcionou)
- [[20-Specs/S10-enlace-pi-de0]] (substituída pela S13)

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
- [[10-Decisoes/ADR-013-encerramento-open-source]]

## Fontes
- [[40-Fontes/hardware]] · [[40-Fontes/fontes-externas]]
- Manuais em texto: [[40-Fontes/spider-user-manual]] · [[40-Fontes/spider-programming-guide]] · [[40-Fontes/smk-servo-motor-card-manual]] · [[40-Fontes/de0-nano-soc-user-manual]]
