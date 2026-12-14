---
status: encerrada
origem: [[10-Decisoes/ADR-012-mimica-pose-no-pi]]
depende: [[20-Specs/S13-enlace-gestos-e-firmware-mimica]]
---
# S12 — Pose e gestos no Pi: R200 → MediaPipe → classificador → UDP

Encerrada em 2026-12-14 (ADR-013): estado final em HANDOFF.md

## Objetivo
O Raspberry Pi 4 lê a cor da R200, estima a pose da pessoa (MediaPipe Pose Landmarker lite), classifica o gesto (**braço levantado** esquerdo/direito, **"oi"** = acenar, ou neutro) com regras ou com um MLP treinado por nós, manda o gesto à DE0 por UDP (protocolo AJG1, definido na [[20-Specs/S13-enlace-gestos-e-firmware-mimica]]) e serve um preview ao vivo (câmera + esqueleto + gesto) para o vídeo da demo.

## Fora de escopo
- Firmware da DE0, receptor UDP e movimentos da aranha ([[20-Specs/S13-enlace-gestos-e-firmware-mimica]]).
- Montagem mecânica e vídeo da demo ([[20-Specs/S14-montagem-minima-e-demo]]).
- Profundidade da R200, ROS 2, LiDAR, SDK `librealsense` (o código de captura pelo SDK foi removido no encerramento (histórico no git); **não reutilizar**). Aqui só a cor, por V4L2.
- Mais de uma pessoa (`num_poses=1`), mais de 4 gestos, cabeça pan/tilt seguindo a pessoa.

## Fatos de entrada
- **Pi** (`ssh aracno-pi`, confirmado na sessão do plano): Ubuntu 24.04.5, Python 3.12.3, **sem pip**, numpy 1.26.4 e cv2 4.6.0 do apt, sem mediapipe; 4 núcleos, 2,7 GB livres, 24 GB de disco; `eth0` sem cabo, netplan `60-eth0-mapper.yaml` (DHCP do Mapper); R200 em `/dev/video4` YUYV 640×480 e 1280×720; `vcgencmd get_throttled` = `0x0`; `~/testes/` tem `r200_teste` e `~/librealsense/build/librealsense.so.1.12.1`. Medições anteriores: [[30-Medicoes/2026-11-06-raspberry-pi-4]].
- **PyPI**: `mediapipe==0.10.18` tem wheel `cp312 manylinux2014_aarch64`; `mediapipe 1.2.3` tem wheel `py3 manylinux_2_28_aarch64`; `ai-edge-litert 2.4.0` e `onnxruntime 1.32.0` têm wheels aarch64 cp312. Modelo `pose_landmarker_lite.task` (5,78 MB; 5 777 746 B) responde 200 em `https://storage.googleapis.com/mediapipe-models/pose_landmarker/pose_landmarker_lite/float16/1/pose_landmarker_lite.task`.
- **PC**: sem scikit-learn; torch 2.11 instalado; `sim/` usa venv próprio com requirements pinados (padrão a copiar para `pi/mimica/.venv`).
- A medição de 2026-11-06 mostrou a R200 **de ponta-cabeça** (por isso `--rotate 180`); a [[20-Specs/S14-montagem-minima-e-demo]] fixa a orientação no berço e a Verificação 3 confere "pessoa de pé no preview".
- `[INFERÊNCIA]` O nó V4L2 da cor é o 3º nó "capture" da R200 (hoje `/dev/video4`); a numeração pode mudar entre boots. Por isso a detecção do nó é por `v4l2-ctl --list-devices`, com `--dev` para forçar.
- `[INFERÊNCIA]` ≥ 6 fps a 640×480 com o modelo lite no Cortex-A72 do Pi 4 (CPU, sem delegado). Não medido; contingência abaixo.

## Contrato
Pacote `pi/mimica/mimica/` (Python 3.12, só numpy/cv2/mediapipe; sem outras dependências na inferência) + scripts na raiz de `pi/mimica/`. Nenhum código equivalente existe no repo.

### Ambiente (`pi/mimica/install.sh`, idempotente, roda no Pi como `aracno`)
1. `sudo apt-get install -y python3-venv python3-pip v4l-utils`; `sudo usermod -aG video aracno`.
2. `python3 -m venv --system-site-packages ~/mimica-venv`; `~/mimica-venv/bin/pip install -r ~/mimica/requirements-pi.txt` com `mediapipe==0.10.18`, `opencv-contrib-python==4.10.0.84` (wheel cp312 aarch64; fixa a versão que o mediapipe puxaria pelo resolvedor), `numpy<2`. Se o `import mediapipe` falhar, `pip install mediapipe==1.2.3` (contingência registrada no fim).
3. `mkdir -p ~/mimica/models && curl -L -o ~/mimica/models/pose_landmarker_lite.task <URL acima>`; conferir tamanho 5 777 746 B.
4. Rede: `sudo rm /etc/netplan/60-eth0-mapper.yaml`; escrever `/etc/netplan/60-eth0-de0.yaml` (`chmod 600`): `eth0: {dhcp4: false, optional: true, addresses: [10.0.0.1/24]}` sem `routes`/`nameservers` (a internet segue pelo `wlan0`); `sudo netplan apply`.
5. O código chega ao Pi pelo PC: `pi/mimica/deploy.sh` = `rsync -a --exclude .venv --exclude __pycache__ pi/mimica/ aracno-pi:~/mimica/` (o orquestrador roda a cada mudança; `~/mimica/models/` fica fora do repo). O `install.sh` roda **no Pi** depois do primeiro `deploy.sh`.

### Módulos
- **`camera.py`**: `class Camera(dev, w=640, h=480, rotate180=False)`: `dev` padrão = primeiro `/dev/v4l/by-id/*Intel*RealSense*-video-index4`-equivalente resolvido por `v4l2-ctl --list-devices` (o nó da cor é o 3º nó "capture" da R200, hoje `/dev/video4`; a numeração pode mudar entre boots), com `--dev` para forçar; `cv2.VideoCapture(dev, cv2.CAP_V4L2)`, `CAP_PROP_FOURCC = YUYV`, `FRAME_WIDTH/HEIGHT`; `read() -> frame BGR | None`, aplicando `cv2.ROTATE_180` se `rotate180` (a medição de 2026-11-06 mostrou a R200 de ponta-cabeça; `--rotate 180` em `run.py` e `record.py`; a S14 fixa a orientação no berço e a Verificação 3 confere "pessoa de pé no preview"). Se não abrir: imprime `camera: não abriu <dev>` e `SystemExit(2)`.
- **`pose.py`**: `class PoseEstimator(model_path)` sobre `mediapipe.tasks.python.vision.PoseLandmarker` (`PoseLandmarkerOptions(running_mode=VisionRunningMode.VIDEO, num_poses=1, min_pose_detection_confidence=0.5)`); `detect(frame_bgr) -> np.ndarray(33,3) [x, y normalizados 0..1, visibility] | None`: converte BGR→RGB, embrulha em `mp.Image(ImageFormat.SRGB)`, e chama `detect_for_video(img, ts)` com `ts = max(int(time.monotonic()*1000), last_ts+1)` (o MediaPipe exige timestamp estritamente crescente).
- **`features.py`** (determinístico, testável sem câmera):
  - índices MediaPipe: 11/12 ombro E/D, 13/14 cotovelo E/D, 15/16 pulso E/D, 23/24 quadril E/D ("E" = esquerda **da pessoa**).
  - `frame_features(lm) -> np.ndarray(18)`: origem = ponto médio dos ombros; escala `s` = distância entre ombros (se `< 1e-3`, `s = 1e-3`); para os 8 pontos [11,12,13,14,15,16,23,24]: `(x-ox)/s, (y-oy)/s` → 16 valores; + `visibility` dos pulsos 15 e 16 → 18.
  - `class WindowFeatures(W=10)`: `push(f18) -> np.ndarray(38)`: média (18) e desvio-padrão (18) da janela + contagem de trocas de sinal da velocidade x do pulso E e do pulso D dentro da janela (2). Antes de encher a janela, repete o primeiro quadro.
  - `mirror(lm) -> lm'`: `x' = 1-x` e troca dos pares (11↔12, 13↔14, 15↔16, 23↔24); `mirror_label`: `braco_esq↔braco_dir`, demais iguais.
  - `GESTURES = ["neutro", "braco_esq", "braco_dir", "oi"]` (índices 0..3 = código de rede).
- **`rules.py`**: `classify_rules(window_lm: list[lm]) -> (gesture, conf)` com o último quadro `lm` e `s` = distância entre ombros: `braco_esq` se `vis[15] >= 0.5` e `y[15] < y[11] - 0.20*s` (imagem: y cresce para baixo); `braco_dir` idem com 16/12; se ambos, o de pulso mais alto; `oi` se, no pulso mais alto, `y_pulso < y_cotovelo` e a velocidade x do pulso trocou de sinal ≥ 2 vezes na janela com amplitude pico-a-pico ≥ `0.30*s` (prioridade sobre braço); senão `neutro`. `conf` = 90 para regra satisfeita, 60 para neutro.
- **`mlp.py`**: `class MlpClassifier`: `load(npz_path)` com `W1 (38×32), b1, W2 (32×4), b2, mu (38), sigma (38), classes`; `predict(f38) -> (gesture, conf 0..100)` = `softmax(relu((f-mu)/sigma @ W1 + b1) @ W2 + b2)`.
- **`protocol.py`**: `pack_gesture(seq:u32, gesture:u8, conf:u8, flags:u8) -> 12 B` = `b"AJG1"` + `<IBBBB` (`reserved=0`); `unpack_status(b) -> (seq, pose, motion, linked)` para `b"AJS1"` + `<IBBBB`. Little-endian. (Formato completo na [[20-Specs/S13-enlace-gestos-e-firmware-mimica]].)
- **`sender.py`**: `UdpSender(ip="10.0.0.2", port=5600, hz=10)`; `send(gesture, conf, person_seen)` com `flags bit0 = person_seen`; `seq` começa em 1 e só cresce; também escuta a porta 5601 (não bloqueante) e expõe `last_status()`.
- **`preview.py`**: `PreviewServer(port=8080)` em `http.server.ThreadingHTTPServer`: `GET /` = página com `<img src=/stream>`; `GET /stream` = MJPEG (`multipart/x-mixed-replace`) do último quadro anotado (linhas entre os 8 pontos + nariz, texto `gesto conf% | fps | DE0: pose/motion/linked`). `update(frame_bgr)` thread-safe (um `threading.Lock`).
- **`run.py`** (`~/mimica-venv/bin/python run.py`): `--classifier rules|mlp` (padrão `mlp` se `model/mlp.npz` existir, senão `rules`), `--model model/mlp.npz`, `--de0 10.0.0.2`, `--port 5600`, `--preview 8080` (0 desliga), `--no-send`, `--width 640 --height 480`, `--rotate 0|180`, `--dev`. Laço: captura → `detect` → se `None`: gesto `neutro`, `conf=60`, `person_seen=0` → senão features → classificador → **suavização**: voto majoritário das últimas 5 predições, e `conf` = média das `conf` dos votos vencedores; se `conf < 70` → gesto `neutro` com `conf=60` → envio a ≤ 10 Hz (`flags bit0 = person_seen`) → preview. Imprime a cada 5 s: `fps=… gesto=… conf=… de0=…`. Ctrl-C sai limpo (envia 3 pacotes `neutro` antes de fechar).
- **`record.py`** (`--label {neutro,braco_esq,braco_dir,oi} --seconds 60 --session s1 --person luiz [--rotate 180]`): contagem regressiva de 3 s no preview, depois grava `<dir do script>/data/<session>_<person>_<label>.csv` (no Pi, `~/mimica/data/`; o orquestrador traz de volta com `rsync aracno-pi:~/mimica/data/ pi/mimica/data/`) com cabeçalho `ts_ms,x0,y0,v0,...,x32,y32,v32` (99 colunas + ts), uma linha por quadro com pose detectada; imprime quadros gravados e fps.
- **`train.py`** (no PC, venv `pi/mimica/.venv` com `requirements-pc.txt`: `numpy<2`, `scikit-learn==1.5.2`): `--train s1 --test s2 --out model/mlp.npz`: lê todos os CSV de `data/`, agrupa por arquivo, monta janelas `W=10` **dentro de cada arquivo** (`features.WindowFeatures`), aplica `mirror` a cada arquivo de treino **e de teste** (dobra os dados e mede os dois lados; troca o rótulo), `StandardScaler` ajustado **só no treino** + `MLPClassifier(hidden_layer_sizes=(32,), activation="relu", max_iter=2000, random_state=0)` treinado só nas sessões `--train`; avalia em `--test`: acurácia, recall por classe e matriz de confusão impressos e salvos em `model/report.md`; exporta `mlp.npz` (`W1=coefs_[0], b1=intercepts_[0], W2=coefs_[1], b2=intercepts_[1], mu=scaler.mean_, sigma=scaler.scale_, classes`). Sai com 1 se acurácia < 0,90.
- **Testes no PC** (`cd pi/mimica && .venv/bin/python -m unittest discover -s tests`): `test_features.py` (landmarks sintéticos → origem/escala/normalização exatas; janela repete o primeiro quadro; `mirror` troca índices e labels), `test_rules.py` (sequências sintéticas: pulso acima do ombro → `braco_*`; pulso oscilando acima do cotovelo → `oi`; parado → `neutro`; ambos levantados → o mais alto), `test_protocol.py` (tamanho 12, magic, roundtrip, little-endian com bytes literais `41 4A 47 31 01 00 00 00 03 5A 01 00` para seq=1, gesto=3, conf=90, flags=1), `test_mlp.py` (rede 2×2 feita à mão → predição e softmax esperados; `load` de um npz gerado no teste).
- `pi/mimica/README.md`: comandos de instalação, gravação, treino, execução e preview.

### Coleta e treino (operados pelo orquestrador)
1. No Pi (R200 montada ou na mão, apontada para a pessoa a 1,5–2,5 m, corpo inteiro ou da cintura para cima no quadro): para cada pessoa (`luiz`, `felipe`) e sessão (`s1`, `s2`, em dias/roupas diferentes), gravar os 4 gestos por 60 s: `record.py --session s1 --person luiz --label oi --seconds 60` (16 gravações, ~16 min). Instruções por gesto: `neutro` = em pé, braços soltos, andando um pouco; `braco_esq/dir` = braço estendido acima da cabeça, parado e com pequenas variações; `oi` = mão acima do cotovelo acenando de um lado para o outro.
2. No PC: `rsync` dos CSV para `pi/mimica/data/`; `.venv/bin/python train.py --train s1 --test s2 --out model/mlp.npz` → acurácia ≥ 0,90 e `report.md`. Se < 0,90: gravar `s3` (mais 8 min), treinar com `--train s1,s3 --test s2`; se ainda < 0,90, `W=15` em `WindowFeatures` e retreinar; a demo cai para `--classifier rules` enquanto isso.
3. `rsync` do `model/` para o Pi; `run.py --classifier mlp` passa a ser o padrão.

## Critérios de aceite
- [PC] `cd pi/mimica && .venv/bin/python -m unittest discover -s tests -v` → todos `ok` (`test_features`, `test_rules`, `test_protocol`, `test_mlp`); as duas mutações da Verificação 1 são acusadas.
- [LAB-Pi] Ambiente: `import mediapipe, cv2, numpy` no `~/mimica-venv` imprime `0.10.18`; modelo com 5 777 746 B; `eth0` = `10.0.0.1/24`; internet ainda pelo Wi-Fi.
- [LAB-Pi] `run.py --no-send --classifier rules` com uma pessoa no quadro, 640×480, com pose: **≥ 6 quadros/s** (linha `fps=`); o preview mostra a pessoa **de pé** com o esqueleto; `braco_dir` ao levantar o braço direito e `oi` ao acenar.
- [LAB-Pi] `train.py --train s1 --test s2`: **acurácia ≥ 0,90 em sessão não vista** (s2), com `model/report.md` contendo recall por classe e matriz de confusão; no Pi, `run.py` (mlp) reconhece os 4 gestos ao vivo.

## Verificação
Em `~/dev/aracno-fpga`, pelo orquestrador, ao fim de cada passo.
1. **Passo 3 (PC)**: `cd pi/mimica && python3 -m venv .venv && .venv/bin/pip install -r requirements-pc.txt && .venv/bin/python -m unittest discover -s tests -v` → todos `ok`. Mutações (restaurar depois): trocar `0.20*s` por `0.02*s` em `rules.py` → `test_rules` falha; trocar `b"AJG1"` por `b"AJG2"` → `test_protocol` falha.
2. **Passo 2 (Pi)**: `ssh aracno-pi '~/mimica-venv/bin/python -c "import mediapipe, cv2, numpy; print(mediapipe.__version__)"'` → `0.10.18`; `ls -l ~/mimica/models/pose_landmarker_lite.task` → 5777746 B; `ip -4 -o addr show eth0` → `10.0.0.1/24`; `ping -c2 1.1.1.1` ainda responde (internet pelo Wi-Fi).
3. **Passo 3 (Pi, ao vivo)**: `~/mimica-venv/bin/python ~/mimica/run.py --no-send --preview 8080 --classifier rules [--rotate 180]` por 30 s com uma pessoa no quadro → linha `fps=` ≥ 6; `http://aracno-pi.local:8080` mostra a pessoa **de pé** (senão trocar o `--rotate`) com o esqueleto; gesto `braco_dir` ao levantar o braço direito e `oi` ao acenar.
4. **Passo 8 (PC)**: `train.py --train s1 --test s2` → `acurácia >= 0.90` e `model/report.md` com matriz de confusão; no Pi, `run.py` (mlp) reconhece os 4 gestos ao vivo.

## Plano
1. Passo 2 — `pi/mimica/install.sh`, `requirements-pi.txt`, `deploy.sh` (Sonnet escreve; o orquestrador roda no Pi por ssh).
2. Passo 3 — pacote `pi/mimica/mimica/`, scripts `run.py`/`record.py`/`train.py`, `requirements-pc.txt`, testes e `README.md` (Sonnet; roda em paralelo com o passo 4 da [[20-Specs/S13-enlace-gestos-e-firmware-mimica]]). Commit `pi: mimica — captura V4L2, pose MediaPipe, regras, UDP, preview, gravação e treino (com testes no PC)`.
3. Passo 8 — gravar sessões s1/s2 (luiz, felipe), treinar, copiar `model/` ao Pi. Commit `pi: dados de gestos (sessões s1/s2) e modelo MLP treinado + relatório`.

## Contingências
- **`mediapipe==0.10.18` não importa no Pi** (GLIBC/ABI) → `mediapipe==1.2.3` (wheel aarch64 py3). Se também falhar → `ultralytics` com `yolov8n-pose.pt` (download público do GitHub) a 320×240, adaptando `pose.py` para devolver os 17 pontos COCO mapeados aos índices usados (ombros 5/6, cotovelos 7/8, pulsos 9/10, quadris 11/12), aceitando ≥ 3 fps como mínimo nesse caso.
- **fps < 6** com MediaPipe lite → `--width 320 --height 240` e detectar a cada 2 quadros (`--det-every 2`, repetindo a última pose); critério passa a ≥ 5 fps.
- **Acurácia < 0,90** após `s3` e `W=15` → demo com `--classifier rules`; registrar nesta spec a acurácia obtida e seguir.

## Evidência
Pendente. Colar aqui: saída dos testes [PC] e das mutações; `fps=` medido no Pi; versão do mediapipe; acurácia, recall por classe e matriz de confusão do `model/report.md`. Sem evidência, status não vira "concluída".

### [PC] 2026-11-25 — commit `b06db75`
Escrito por Sonnet (subagente `task`).
- `cd pi/mimica && .venv/bin/python -m unittest discover -s tests` (venv de **Python 3.12**: o `python3` do PC é 3.14 e não tem wheel de `numpy<2`/`scikit-learn==1.5.2`) → `Ran 42 tests … OK`.
- Mutações (restauradas): `ALTURA_BRACO = 0.20 → 0.02` em `rules.py` → `FAIL: test_limiar_de_altura_0_20_s`; `b"AJG1" → b"AJG2"` em `protocol.py` → `FAILED (failures=2)`.

### [LAB-Pi] 2026-11-25 — instalação e primeira medição (sem pessoa)
- `install.sh` no Pi: `mediapipe 0.10.18`, `cv2 4.10.0`, `numpy 1.26.4`; `pose_landmarker_lite.task` 5 777 746 B; `eth0 10.0.0.1/24`; `ping 1.1.1.1` pelo Wi-Fi ok.
- `run.py --no-send --preview 8080 --classifier rules`, câmera `/dev/video4` olhando o teto (**ninguém no quadro**): `fps=` 5,8 / 4,6 / 6,7 / 3,8 / 7,0 / 5,5 a 640×480; a 320×240: 7,6 / 7,6 / 7,6 / 5,8. Preview MJPEG respondeu em `http://aracno-pi.local:8080`.
- `vcgencmd get_throttled` = **`0x50000`** depois desses testes (era `0x0` no início da sessão): subtensão e throttling ocorreram; a fonte do Pi tem de ser trocada antes de medir o critério de fps.

### [LAB-Pi] 2026-11-25 — ao vivo com o Luiz na frente da câmera
- `run.py --no-send --preview 8080 --classifier rules` com uma pessoa no quadro, 50 s: médias de 5 s de **`fps=` 6,5 / 6,6 / 7,2 / 8,2 / 7,3 / 7,8 / 8,5 / 6,7 / 7,0 / 6,7** a 640×480 (critério ≥ 6: **ok**). Imagem já de pé: **sem `--rotate`**. O espelho está certo: o braço direito da pessoa aparece à esquerda da imagem e sai como `braco_dir`. Com as regras, `braco_dir`/`braco_esq` são reconhecidos; `oi` saiu uma vez em ~15 s de aceno (fraco: fica para o MLP).
- **1ª gravação s1 descartada:** câmera inclinada para o teto e pessoa sentada perto. Ombros em y ≈ 1,00 (borda de baixo), pulsos fora do quadro (y 1,1–1,5). O pulso direito ficou acima do ombro em 0 % dos quadros do `braco_dir`, e o MLP de teste deu 0,40.
- **s1 regravada** depois de conferir o enquadramento (pessoa em pé, câmera baixa olhando para cima, como na aranha; ombros em y 0,70–0,75; largura dos ombros s 0,23–0,26): `neutro` 457 quadros (7,5 fps), `braco_dir` 484 (8,0), `braco_esq` 387 (6,4), `oi` 451 (7,5). Na conferência de cada arquivo: `braco_dir` com o pulso D acima do ombro em 84 % dos quadros; `braco_esq` com o pulso E em 96 %; `neutro` com 0–1 %; `oi` com a mão acima do cotovelo em 96 % (E 48 % + D 48 %).
- **Teste preliminar, não é o critério** (o critério exige sessão não vista): 70 % de cada arquivo da s1 para treino e os 30 % finais para teste, quadro a quadro e sem a votação do `run.py`. MLP W=10 → **0,865** (recall: neutro 0,99, braco_esq 0,88, braco_dir 0,87, oi 0,72; o `oi` se confunde com `braco_*`). W=15 → 0,81; W=20 → 0,79: **fica W=10**. As regras, nos mesmos arquivos, acertam neutro 0,99, braco_dir 0,49, braco_esq 0,63, oi 0,53: braço parado com pequenas oscilações dispara `oi`.
- Pendente: s2 (outro dia/roupa) e uma 2ª pessoa; treino `--train s1 --test s2`; acurácia ≥ 0,90.
