---
data: 2026-12-02
modelo: orquestrador + Sonnet (task) + Opus (reviewer); resumo escrito em 2026-12-14
specs: [[20-Specs/S03-firmware-base-e-seguranca]], [[20-Specs/S13-enlace-gestos-e-firmware-mimica]], [[20-Specs/S12-pose-e-gestos-no-pi]], [[20-Specs/S14-montagem-minima-e-demo]]
---
# Sessão 2026-12-02 — da mímica que cai à mímica rápida, com standby e dança

Dia inteiro de lab com a aranha montada (Pi + R200 + power bank a bordo). Resumo reconstruído da Evidência da S13/S03/S14 e do `git log`; os números são os medidos naquele dia.

## Feito
- Commits, em ordem:
  - `b50772f`, `8d3b75c`, `3c41f86`, `d7cc83a` (12:17–12:32) — suporte da R200: furos a 61 → 63 → 62 → **62,5 mm** e furo de 3,6 mm. As duas medidas de paquímetro no acrílico discordavam (vão interno de 59 mm com furos de Ø 4 mm = 63 mm; largura de 70,5 mm com furos a 2,5 mm da borda = 61,5 mm); 62,5 mm cabe nas duas.
  - `b16c4c8` (14:51) — `--costas`: câmera atrás da aranha, espelho invertido e aceno com a pata da frente esquerda (`M_WAVE_LF`).
  - `781dcc0` (15:32) — **início sem esticar as patas** (S03): `PwmBank::arm_dark` arma o PWM da Terasic com a saída desligada, `M_STAND` solta um servo por passo já na pose deitada e testa cada pata. Antes, o `CSpider::Init` levava as 18 juntas a 0° (patas na horizontal) e a aranha escorregava da mesa.
  - `2b27c46` (16:02) — **transferência de peso** antes de levantar a pata (`--apoio 1..3`) e descida uma pata por vez.
  - `e970543` (17:07) — **mímica rápida com balanço**, **standby** (dorme até o "oi") e Pi seguindo a pessoa maior.
  - `a4b50aa` (17:19) — `LEAN_BASE 55`: corpo mais baixo com a pata no ar.
  - `3d5f270` (17:37) — **aceno com lado** (`oi` = mão direita → pata esquerda; `oi_esq` = mão esquerda → pata direita); o Pi volta a seguir 1 pessoa (`--pessoas N`).
  - `0e2a49b` (17:57) e `d5f1a83` (18:05) — **dança** (`M_DANCE`, gesto `danca` = dois braços levantados e parados) e `--demo dancar`; nomes dos novos estados no status da DE0. Este é o firmware que ficou na aranha.

## Verificado
- **Início novo (S03):** `--demo stand --sensors 0x20 --speed 30 --max-s 20` com a aranha na mesa: "em pé; segurando posicao", sem aviso do `arm_dark`, placa sem reiniciar. Luiz: "o início ficou ótimo". Opus APROVADO; 7 mutações acusadas.
- **Mímica ao vivo com a câmera (primeira vez):** Pi com `run.py --classifier rules --rotate 180`; Luiz: "levantou os braços certinho, e deu oi!".
- **Quedas no aceno:** com o `ByeBye` da Terasic portado, Pi + power bank + R200 a bordo e bateria em 2 de 4 LEDs, a DE0 reiniciou em 5 acenos (uma delas com `--costas`).
- **Queda na mímica rápida (17:10, `e970543`, joelhos das outras patas ainda a 45°):** a DE0 reiniciou no `M_RAISE_LF`, ~0,8 s com a pata esquerda no alto, parada (o WAVE, com a pata no ar ~2,5 s, tinha passado). Hipótese `[INFERÊNCIA]`: > 65 W → `LEAN_BASE 55`. Nas quedas, o Pi mostrava subtensão (`get_throttled` `0x50000`/`0x50005`). Causa provável `[INFERÊNCIA]`: pico de potência (> 65 W corta o CPLD da SMK) com 5 patas carregando o peso extra, agravado por bateria meio descarregada.
- **1ª transferência de peso (16:09, bateria trocada, `--apoio 2`):** roteiro inteiro sem queda, mas **7,6 s** para levantar, 7,1 s para baixar a LF, 8,9 s para acenar e 7,0 s para baixar a RF; a aranha pendia para o lado da pata levantada.
- **Mímica rápida (balanço):** o corpo se inclina para a diagonal oposta 0,3 s antes de a pata sair do chão. Medido na bancada (17:10): boot do standby **6,0 s**; **RAISE 2,1 s, WAVE 3,7 s, LOWER 2,0 s** (num modelo da rampa do PWM: 2,04 / 3,70 / 2,04 s).
- **Corpo baixo (`a4b50aa`), com a câmera, 17:30–17:45:** 15 min sem queda; 9 acenos (`M_WAVE` 3,8 s + `M_LOWER_RF` 2,1 s cada); `M_RAISE_LF` **segurado 4,6 s sem corte**; ao parar o Pi, 15 s depois `M_LIE_DOWN` → servos desligados → dormindo; `--max-s 900` chegou ao fim com 45 000 ciclos, p99 20 000 µs, 0 timeouts. Pi a 6 fps com 1 pessoa (com `num_poses=3`, 3 fps → padrão 1; depois medido 8,2 fps × 4,0 fps).
- **Aceno com lado:** Luiz, 17:55: "funcionou! acenou com as duas patas."
- **Dança:** revisão Opus APROVADA (2 ressalvas aplicadas); depois, relato do Luiz de uma rodada ao vivo com a câmera (sem log na S13). A dança leva ~8,6 s a `--speed 30`.
- `--costas` (`b16c4c8`): `make -C firmware test` verde, 3 mutações acusadas, Opus APROVADO (S13).

## Pendente para humano
- `--costas` na aranha com o balanço novo (a única tentativa foi uma das quedas).
- Vídeo da demo (S14), sessão s2 e treino do MLP (S12), medir a latência oi → aceno com a câmera (esperado ~1 s + 6 s de boot).
- Teste `stand` + `kill -STOP` do watchdog com servos (S11).

## Aprendido
- A SMK corta por potência de pico, não só por bateria baixa: segurar uma pata no ar com os joelhos das outras a 45° cortou mesmo com bateria razoável; abaixar o corpo (`LEAN_BASE 55`) resolveu.
- Transferir o peso devagar (7–9 s por gesto) é seguro mas não serve para uma demo; o balanço de 0,3 s com o corpo baixo faz o mesmo em 2 s.
- O IP PWM da Terasic só arma com `HIGH_DUR == 75000` e nesse instante pula para 0°: armar com a saída desligada (ABORT) evita as patas esticadas.
- O `run.py` escondia uma DE0 reiniciada porque mantinha o último status; agora mostra `DE0: --` depois de 1,5 s sem resposta.
- `--pessoas > 1` derruba o fps do Pi pela metade; o padrão voltou a 1.
- Uma bateria cheia por rodada de testes: 3 baterias descarregaram neste dia.
