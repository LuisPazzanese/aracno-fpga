# pi/mimica — pose e gestos no Raspberry Pi (ADR-012, S12)

A R200 no Pi 4 alimenta o MediaPipe Pose Landmarker (lite); um classificador de gestos
(regras ou MLP treinado por nós) decide `neutro | braco_esq | braco_dir | oi | oi_esq | danca`; o Pi manda o
gesto por UDP à DE0 (AJG1, porta 5600) e lê o status (AJS1, porta 5601). "E"/"D" = esquerda/direita
**da pessoa**. Protocolo e firmware: S13.

Layout: `mimica/` (pacote), `run.py`, `record.py`, `train.py`, `tests/`, `install.sh`, `deploy.sh`.
`models/` (modelo de pose, baixado pelo `install.sh`), `data/` (CSV gravados) e `model/` (MLP treinado).

## PC — testes e treino

Use Python 3.12 (o mesmo do Pi; `numpy<2` e `scikit-learn==1.5.2` não têm wheel para 3.14):

```
cd pi/mimica
python3.12 -m venv .venv && .venv/bin/pip install -r requirements-pc.txt
.venv/bin/python -m unittest discover -s tests -v
```

Os testes só precisam de numpy (`test_train.py` pula sem scikit-learn); nada importa mediapipe ou cv2.

## Pi — instalação

```
pi/mimica/deploy.sh                    # PC: rsync -> aracno-pi:~/mimica/ (rode a cada mudança)
ssh aracno-pi '~/mimica/install.sh'    # uma vez; idempotente
```

`install.sh`: pacotes do apt + grupo `video`; venv `~/mimica-venv` (`--system-site-packages`) com
`requirements-pi.txt` (se o `import mediapipe` falhar, tenta `mediapipe==1.2.3`); modelo de pose em
`~/mimica/models/` (confere 5 777 746 B); netplan `eth0` = `10.0.0.1/24` (sem rota; a internet segue
pelo Wi-Fi; remove o `60-eth0-mapper.yaml` se existir). Acrescentei `ignore-carrier: true` para o
endereço existir mesmo sem cabo. O `deploy.sh` não usa `--delete`: `models/` e `data/` no Pi ficam.

## Câmera

`camera.py` lê `v4l2-ctl --list-devices`, pega os nós `/dev/videoN` do bloco "RealSense" e testa cada
um em ordem: fica o primeiro que aceita YUYV 640×480 (formato lido de volta) e entrega um quadro.
`--dev /dev/videoN` força um nó. A R200 pode aparecer de ponta-cabeça: use `--rotate 180`
(a orientação certa é a que mostra a pessoa de pé no preview).

## Gravar gestos (no Pi)

```
~/mimica-venv/bin/python ~/mimica/record.py --session s1 --person luiz --label oi --seconds 60 [--rotate 180]
```

`--label` ∈ `neutro, braco_esq, braco_dir, oi, oi_esq, danca`; `--session`/`--person` sem `_`. Contagem de 3 s no
preview, depois grava `data/<sessao>_<pessoa>_<rotulo>.csv` (`ts_ms,x0,y0,v0,...,x32,y32,v32`, um
quadro por linha com pose detectada; sobrescreve se existir). Traga os CSV para o PC:
`rsync -a aracno-pi:~/mimica/data/ pi/mimica/data/`.

- `neutro`: em pé, braços soltos, andando um pouco.
- `braco_esq` / `braco_dir`: braço estendido acima da cabeça, parado e com pequenas variações (a regra aceita pico a pico < 0,20·s).
- `oi`: mão **direita** (da pessoa) acima do cotovelo, acenando de um lado para o outro; `oi_esq`: o mesmo com a mão esquerda
  (código de rede 4). `danca` (5): os dois braços estendidos acima da cabeça, parados. No treino, o espelho de cada `oi` vira `oi_esq` e vice-versa; as gravações antigas de `oi` (s1) valem
  se foram feitas com a mão direita.

**Enquadramento antes de gravar** (a 1ª s1 foi perdida por isso): câmera na altura e na inclinação da aranha (baixa,
olhando um pouco para cima), pessoa **em pé e de frente** a 1,5–2,5 m, ombros entre 35 % e 75 % da altura da imagem,
mão levantada dentro do quadro, ninguém mais perto da câmera. Confira no preview antes de cada sessão.

## Treinar (no PC)

```
.venv/bin/python train.py --train s1 --test s2 --out model/mlp.npz
```

Janelas W=10 dentro de cada arquivo; cada arquivo entra também espelhado (treino e teste);
`StandardScaler` só no treino; MLP 38-32-4. Imprime acurácia, recall e matriz de confusão, grava
`model/report.md` e `model/mlp.npz`; sai com 1 se a acurácia for < 0,90 (o modelo é gravado mesmo
assim: não use um `mlp.npz` reprovado, rode com `--classifier rules`). Depois `deploy.sh` leva o `model/` ao Pi.

## Rodar (no Pi)

```
~/mimica-venv/bin/python ~/mimica/run.py --preview 8080 [--rotate 180] [--classifier rules|mlp] [--no-send]
```

Padrão: `mlp` se `model/mlp.npz` existir, senão `rules`. Preview em `http://aracno-pi.local:8080`
(câmera + esqueleto + `gesto conf% | fps | DE0: <pose> <motion>`). Envia a ≤ 10 Hz para `10.0.0.2:5600`
(`--de0`, `--port`); suaviza por voto das **últimas 3** predições (eram 5: menos latência) e
`conf < 70` vira `neutro`.
Imprime a cada 5 s `fps=… gesto=… conf=… de0=…`.

**Pessoa seguida:** padrão `--pessoas 1` (o MediaPipe detecta uma só). `--pessoas 2` ou `3` detecta até N por quadro e
segue a de maior distância entre ombros (pontos 11–12, em pixels), isto é, a mais perto; no preview ela tem o esqueleto
verde e as demais, cinza. **Custo:** o detector roda em todo quadro; medido no Pi 4, 1 pessoa = 8,2 fps e 2 ou 3 = 4,0 fps.

**Status da DE0** (AJS1): `DE0: <pose> <motion>`, com pose = `em_pe`, `pata_esq_no_ar`, `pata_dir_no_ar`, `dormindo`,
`acordando` (poses 3–4–5 do standby) ou `deitando`, e motion = nome do `motor::Motion`. Status com mais de 1,5 s
mostra `DE0: --` (sem link ou sem resposta), não o último valor.

**Regras de gesto** (contingência sem MLP; origem = meio dos ombros, s = distância entre ombros, janela de 10 quadros):
- `oi` (mão direita) / `oi_esq` (mão esquerda): o pulso, acima do cotovelo **e** ≥ 3 trocas de sinal da velocidade em x **e** pico a pico do x ≥ 0,35·s; as duas mãos acenando → `oi`; lado = o mesmo de `braco_dir`/`braco_esq`
  (direita/esquerda **da pessoa**, índices 16/15 do MediaPipe);
- `danca`: os dois pulsos acima do ombro (y < ombro − 0,20·s) **e** parados (pico a pico do x < 0,20·s cada); vem depois de `oi`/`oi_esq` (um aceno vale mais) e antes de `braco_*`;
- `braco_*`: um só pulso acima do ombro (y < ombro − 0,20·s) **e** mão parada (pico a pico do x < 0,20·s);
- mão que mexe entre 0,20·s e 0,35·s (aceno fraco), ou com menos de 3 trocas, não é nem um nem outro: `neutro`. Ctrl-C (ou SIGTERM) envia 3 pacotes `neutro` e sai.
Contingência de desempenho: `--width 320 --height 240 --det-every 2`.

## Suporte da R200 e montagem (S14)

`suporte_r200.scad` (parâmetros no topo) gera `suporte_r200.stl` e as vistas `suporte_r200_{iso,lado,cima}.png`:
ponte de dois pés de 25 mm (furos M3 a `FURO_DIST` = 62,5 mm), travessa e berço em U que inclina a R200
`TILT` = 10° para cima, com rasgo para o cabo USB na ponta direita. A peça mede 136,6 × ~17 × ~42 mm.

```
~/.local/bin/openscad -o suporte_r200.stl suporte_r200.scad
~/.local/bin/openscad --render -D 'PARA_IMPRESSAO=false' -o suporte_r200_iso.png --imgsize=1024,768 --camera=0,0,20,60,0,200,330 suporte_r200.scad
```

**Antes de imprimir (obrigatório):**
- Medidas do Luiz, já aplicadas (paquímetro, 2026-11-26): duas medidas discordam, vão interno de 59 mm entre os furos Ø4 mm
  (→ 63 mm centro a centro, leitura direta, mais confiável) e acrílico de 70,5 mm com furos a 2,5 mm da borda (→ 61,5 mm);
  usamos **62,5 mm**, a no máximo 0,5 mm de qualquer das duas, dentro da folga dos furos (peça 3,6 mm, acrílico 4 mm);
  acrílico de 3 mm;
  R200 **130 × 20 × 10 mm**; cabo saindo na **ponta direita** (`CABO_LADO="dir"`).
- Parafuso: cabeça no ombro de 4 mm dentro do pé, porca embaixo do acrílico: M3x12 (M3x16 também serve).
- Se o cabo ficar do lado errado, gire a R200 180° no berço e use `--rotate 180` no `run.py`/`record.py`.
- **Frente da aranha:** no chão, com 50 cm livres: `./aracno --demo walk 2 --sensors 0x20`; o lado para onde ela
  anda é a frente. O suporte vai nos dois furos do acrílico desse lado (o RJ45/UART, se a suposição se confirmar;
  senão, os de trás; o `.scad` é o mesmo).

**Impressão:** o STL já sai deitado com a face de trás na mesa (`PARA_IMPRESSAO = true`), sem suporte: os pés e a
travessa são só o contorno de cada camada e o berço sobe em camadas. PLA, camada 0,2 mm, 4 perímetros, 30 % de
preenchimento. Aprovar as PNGs (Luiz) antes de imprimir.

**Montagem mínima:**
1. Suporte nos dois furos do acrílico (parafuso pelo furo largo do pé até o ombro; porca embaixo).
2. R200 no berço com **fita dupla-face** na parede de trás (ela tem ímã atrás e nenhum furo). A orientação certa
   é a que o preview mostra a pessoa **de pé**; se estiver de ponta-cabeça, usar `--rotate 180` no `run.py`/`record.py`
   em vez de mexer na peça. Cabo da R200 na porta USB 3 (azul) do Pi.
3. Power bank deitado no acrílico com velcro (fita adesiva dos dois lados); Pi sobre o power bank com velcro,
   portas USB/Ethernet viradas para trás. Power bank com saída **≥ 5 V/3 A**; cabo USB-A→USB-C curto (≤ 30 cm) ao Pi.
   Sem power bank: demo parada, Pi na fonte oficial 5 V/3 A com cabo longo.
4. Cabo Ethernet Pi ↔ DE0 (≤ 50 cm), IPs fixos 10.0.0.1 / 10.0.0.2.
5. Conferir: `./aracno --demo stand --sensors 0x20 --speed 20 --max-s 12` com tudo a bordo → `em pé; segurando posicao`,
   sem LED WARN; `vcgencmd get_throttled` = `0x0` no Pi com `run.py` rodando.
