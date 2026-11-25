# pi/mimica — pose e gestos no Raspberry Pi (ADR-012, S12)

A R200 no Pi 4 alimenta o MediaPipe Pose Landmarker (lite); um classificador de gestos
(regras ou MLP treinado por nós) decide `neutro | braco_esq | braco_dir | oi`; o Pi manda o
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

`--label` ∈ `neutro, braco_esq, braco_dir, oi`; `--session`/`--person` sem `_`. Contagem de 3 s no
preview, depois grava `data/<sessao>_<pessoa>_<rotulo>.csv` (`ts_ms,x0,y0,v0,...,x32,y32,v32`, um
quadro por linha com pose detectada; sobrescreve se existir). Traga os CSV para o PC:
`rsync -a aracno-pi:~/mimica/data/ pi/mimica/data/`.

- `neutro`: em pé, braços soltos, andando um pouco.
- `braco_esq` / `braco_dir`: braço estendido acima da cabeça, parado e com pequenas variações.
- `oi`: mão acima do cotovelo, acenando de um lado para o outro.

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
(câmera + esqueleto + `gesto conf% | fps | DE0: pose/motion/linked`). Envia a ≤ 10 Hz para `10.0.0.2:5600`
(`--de0`, `--port`); suaviza por voto das últimas 5 predições e `conf < 70` vira `neutro`.
Imprime a cada 5 s `fps=… gesto=… conf=… de0=…`. Ctrl-C (ou SIGTERM) envia 3 pacotes `neutro` e sai.
Contingência de desempenho: `--width 320 --height 240 --det-every 2`.
