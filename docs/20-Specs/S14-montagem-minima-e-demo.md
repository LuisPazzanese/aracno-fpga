---
status: encerrada
origem: [[10-Decisoes/ADR-012-mimica-pose-no-pi]]
depende: [[20-Specs/S12-pose-e-gestos-no-pi]], [[20-Specs/S13-enlace-gestos-e-firmware-mimica]]
---
# S14 — Montagem mínima e demo "a aranha copia a pessoa"

Encerrada em 2026-12-14 (ADR-013): estado final em HANDOFF.md

## Objetivo
Pi 4, R200 e power bank vão a bordo da aranha com montagem mínima (velcro + um suporte impresso para a R200); a demo roda ao vivo — a pessoa levanta o braço, acena, sai do quadro, e a aranha espelha — e fica gravada em vídeo (aranha + preview do Pi lado a lado) e documentada no diário.

## Fora de escopo
- Software de pose/gestos ([[20-Specs/S12-pose-e-gestos-no-pi]]) e firmware/enlace ([[20-Specs/S13-enlace-gestos-e-firmware-mimica]]).
- Caminhar durante a demo; cabeça pan/tilt; LiDAR (não existe mais no plano).
- Fixação definitiva (parafusos no acrílico além dos dois pés do suporte), carenagem, cabeamento limpo.

## Fatos de entrada
- Pi e R200: [[30-Medicoes/2026-11-06-raspberry-pi-4]]; R200 em USB 3.0 (porta azul); `vcgencmd get_throttled` = `0x0` medido sem carga.
- Placa e SMK: corte do CPLD da SMK com bateria < 5,9 V por 2 s ou > 65 W por 0,2 s (LED vermelho na SMK + DE0 apagada); o robô **nunca ficou em pé** com bateria até a S03 ([[20-Specs/S03-firmware-base-e-seguranca]]). Testes de software: DE0 na fonte 5 V do jack dela, SMK desligada ([[HANDOFF]]).
- `[INFERÊNCIA]` `FURO_DIST = 62.23` mm entre os furos M3 do acrílico: vem do desenho mecânico da DE0 (`Schematic/de0-nano-soc_mechanism.pdf`), supondo que o acrílico usa os mesmos furos da placa — **medir no acrílico antes de imprimir**.
- `[INFERÊNCIA]` A frente da aranha é o lado do RJ45/UART (suposição do Luiz); confirmar no lab (passo de montagem abaixo).
- `[INFERÊNCIA]` Dimensões da R200 `R200_L=130, R200_W=20, R200_H=7` mm (+ folga 0,6): **medir a R200 com paquímetro antes de imprimir** e ajustar os parâmetros. A R200 tem ímã atrás e nenhum furo.
- `[INFERÊNCIA]` Consumo: o LiDAR não existe mais; a R200 vai pelo USB do Pi; uma saída do power bank **≥ 5 V/3 A** na porta do Pi basta. Peso do power bank ≤ 200 g como ponto de partida para a contingência da SMK. Não medido.
- Gerar STL: `~/.local/bin/openscad -o suporte_r200.stl suporte_r200.scad`.

## Contrato
### Frente da aranha
Confirmar no lab com `./aracno --demo walk 2 --sensors 0x20`: a direção em que ela anda é a frente. O suporte vai nos **dois furos do acrílico do lado da frente** (RJ45/UART se a suposição do Luiz se confirmar; senão, nos de trás).

### Suporte (`pi/mimica/suporte_r200.scad`, parâmetros no topo)
- Ponte com dois pés de 25 mm de altura nos furos M3 do acrílico (`FURO_DIST = 62.23` [INFERÊNCIA]), travessa superior, e um berço em U para a R200 (`R200_L=130, R200_W=20, R200_H=7` + folga 0,6) com inclinação `TILT=10` graus para cima e um rasgo para o cabo.
- Orientação da R200 no berço: a mesma com que o preview mostrar a pessoa de pé (ajustar `--rotate` em vez da peça). Fixação da R200 no berço por fita dupla-face.
- PLA, 4 perímetros, 30 % de preenchimento.
- Entregas: `suporte_r200.scad`, `suporte_r200.stl` e imagens `suporte_r200_*.png` para **aprovação do Luiz antes de imprimir**.
- O `.scad` é o mesmo se a frente for o lado de trás (`FURO_DIST` do lado curto nos dois casos).

### Pi, power bank e cabos
- Power bank deitado no acrílico com velcro (fita adesiva dos dois lados), Pi sobre o power bank com velcro, portas USB/Ethernet viradas para trás.
- Cabo USB-A→USB-C curto (≤ 30 cm) do power bank ao Pi; cabo da R200 na porta USB 3 azul; cabo Ethernet Pi ↔ DE0 (≤ 50 cm).
- Power bank: **≥ 5 V/3 A** na porta do Pi (1 saída basta).
- Enquanto não houver power bank: demo parada com a fonte oficial 5 V/3 A do Pi e cabo longo; esta spec registra "montagem parcial".
- Fiação a confirmar após montar: `vcgencmd get_throttled` = `0x0` no Pi com `run.py` rodando.

### Demo
1. Placa: `.rbf` S11 já instalado; `tools/uart.py push firmware/build/aracno /home/root/aracno`; `tools/board-net.sh` se for o caso.
2. Terminais: (a) Pi: `~/mimica-venv/bin/python ~/mimica/run.py --preview 8080`; (b) placa (UART, SMK ligada, aranha no chão com 50 cm livres, bateria carregada): `./aracno --mimica --sensors 0x20 --speed 30`.
3. Roteiro da demo (60–90 s): pessoa a ~2 m de frente para a aranha; (1) parado → aranha em pé; (2) levanta o braço direito → aranha levanta a pata da frente esquerda; (3) abaixa → aranha baixa; (4) braço esquerdo → pata direita; (5) acena → aranha acena 3× e volta; (6) sai do quadro → aranha fica parada em pé.
4. Vídeo: celular filma a aranha e a pessoa; no PC, `http://aracno-pi.local:8080` em tela cheia e gravação de tela (`wf-recorder`/OBS/o que houver instalado); juntar lado a lado com `ffmpeg -i aranha.mp4 -i preview.mp4 -filter_complex "[0:v][1:v]hstack=inputs=2" -c:v libx264 -crf 20 demo.mp4` (cortes de sincronização com `-ss`). Guardar em `~/dev/aracno_media/mimica-demo-<data>.mp4` (fora do git); registrar caminho, duração e sha256 nesta spec.
5. Evidência: S12 (fps medido, acurácia e matriz de confusão), S13 (saída do `gesture_send.py` e do `--mimica` no lab, tempo de reação medido com o status AJS1: gesto estável → `start` do movimento), S14 (`stand` com carga, `get_throttled`, vídeo). Diário `docs/50-Diario/<data>-mimica.md`; `docs/HANDOFF.md` §1–§5 e §10 reescritos para o pivô (o diagrama do §2 sem Mapper; o §5 vira "Pi 4 e R200").

## Critérios de aceite
- [PC] `suporte_r200.scad` gera `suporte_r200.stl` sem erro com `openscad` e as imagens `suporte_r200_*.png` existem para aprovação do Luiz.
- [LAB] Frente da aranha confirmada com `./aracno --demo walk 2 --sensors 0x20` e registrada.
- [LAB] Com Pi + R200 + power bank a bordo: `./aracno --demo stand --sensors 0x20 --speed 20 --max-s 12` → `em pé; segurando posicao`, **sem corte da SMK** (sem LED WARN); `vcgencmd get_throttled` → `0x0`.
- [LAB] `demo.mp4` gravado, **60–90 s**, mostrando os 6 passos do roteiro; caminho, duração e **sha256** registrados na Evidência.

## Verificação
1. **Passo 9 (LAB)**: com Pi + R200 + power bank a bordo, `./aracno --demo stand --sensors 0x20 --speed 20 --max-s 12` → `em pé; segurando posicao`, sem LED WARN; `vcgencmd get_throttled` → `0x0`.
2. **Passo 10**: `demo.mp4` existe, 60–90 s, mostra os 6 passos do roteiro; sha256 na Evidência (`sha256sum`; duração por `ffprobe`).
3. **Passo 9 (PC)**: `~/.local/bin/openscad -o pi/mimica/suporte_r200.stl pi/mimica/suporte_r200.scad` sai com 0; imagens geradas e mostradas ao Luiz antes de imprimir.

## Plano
9. Montagem mínima — Sonnet escreve o OpenSCAD; Luiz imprime e monta. Commit `pi: suporte impresso da R200 (OpenSCAD) e montagem mínima`.
10. Demo, vídeo e evidência — orquestrador + Luiz. Commit `docs: evidência [LAB] da mímica, vídeo da demo, HANDOFF atualizado`.

## Contingências
- **Frente da aranha é o lado oposto ao RJ45** → suporte nos furos de trás; o `.scad` é o mesmo (`FURO_DIST` do lado curto nos dois casos).
- **Sem power bank no dia** → demo parada, Pi na fonte oficial com cabo longo; registrar "montagem parcial" na Evidência.
- **Aranha derruba a SMK ao levantar com a carga a bordo** → reduzir carga (power bank menor, ≤ 200 g) e repetir; se persistir, demo com o Pi fora da aranha (câmera num tripé) e a aranha copiando do chão, mantendo todo o software igual.
- **`FURO_DIST` ou dimensões da R200 não conferem na medição** → ajustar os parâmetros do `.scad` antes de imprimir; nada é impresso sem medir.

## Evidência
Pendente. Colar aqui: medições do acrílico e da R200; imagens do suporte; frente da aranha confirmada; saída do `stand` com carga e `get_throttled`; fotos da montagem; caminho, duração e sha256 do vídeo. Sem evidência, status não vira "concluída".

### [LAB] 2026-11-25 — medidas para o suporte (Luiz)
- Acrílico: furos do lado da frente a **60 mm** centro a centro ("6 cm"; conferir com paquímetro se veio de régua), furos de 3 mm, espessura 3 mm. A [INFERÊNCIA] de 62,23 mm estava 2,2 mm fora.
- R200: **130 × 20 × 10 mm**; a espessura era 7 mm na [INFERÊNCIA]. Cabo USB na **ponta direita**.
- `suporte_r200.scad` atualizado (`FURO_DIST=60`, `R200_H=10`, `CABO_LADO="dir"`); STL e PNGs regenerados sem erro (`Status: NoError`); peça com 136,6 × ~17 × ~42 mm. **PNGs vistas pelo Luiz; impressão marcada para 2026-11-26.** Pi sem suporte impresso: velcro no power bank, como no plano.

### [LAB] 2026-11-26 — 1ª impressão não alinhou; furos medidos com paquímetro (Luiz)
- A peça impressa com `FURO_DIST=60` saiu certa no resto, mas os furos não alinharam com os do acrílico.
- Duas medidas com paquímetro que discordam em 1,5 mm: (a) vão entre as bordas **internas** dos furos do acrílico = **59 mm**, furos de **Ø 4 mm** (não 3) → 63 mm centro a centro; (b) acrílico com **70,5 mm** de largura e **2,5 mm** da borda do acrílico até a borda de cada furo → 70,5 − 2×(2,5 + 2) = 61,5 mm. Conferência da impressora: a peça da 1ª impressão mediu 56,5 mm de vão interno (modelo 56,6) → escala certa.
- Escolha: **62,5 mm**. (a) é uma leitura direta do paquímetro e tende a ser mais confiável que (b), que soma 3 medidas; 62,5 fica a no máximo 0,5 mm do real em qualquer dos dois casos → desalinhamento ≤ 0,25 mm por furo se (a), ≤ 0,5 mm se (b), dentro da folga com parafuso M3 de (3,6 − 3,0)/2 + (4,0 − 3,0)/2 ≈ 0,8 mm por furo.
- `suporte_r200.scad`: `FURO_DIST=62.5`, `FURO_D=3.6` (era 3,4; furo impresso sai menor). STL e PNGs regenerados (`Status: NoError`); corte do STL de montagem a z = 1 mm: furos em x = ±31,25 mm, Ø 3,60 mm. Peça com 136,6 × 42,1 × 17,4 mm na posição de impressão. Reimpressão com as mesmas configurações.

### [LAB] 2026-12-14 — vídeo da demo publicado
- Vídeo "Aranha robo insper 2026" no YouTube: <https://youtu.be/i5KNog_xmvk> (canal do Luiz). Publicado em vez do arquivo local previsto no passo 10 (sem caminho/sha256 no PC); o link substitui o "em breve" do `README.md`.
- Ainda sem registro: `get_throttled = 0x0` com a carga a bordo (deu `0x50000`/`0x50005` em 2026-12-02) e a frente da aranha com `--demo walk 2`. Por isso o status fica `encerrada`, não `concluída`.
