#!/usr/bin/env bash
# Instala o ambiente da mímica no Raspberry Pi (rodar NO Pi, como usuário aracno,
# depois do primeiro deploy.sh). Idempotente: pode rodar de novo sem estragar nada.
#   1. pacotes do apt e grupo video
#   2. venv ~/mimica-venv (--system-site-packages) + mediapipe
#   3. modelo pose_landmarker_lite.task
#   4. rede: eth0 fixa em 10.0.0.1/24 (cabo direto para a DE0); internet segue pelo wlan0
set -euo pipefail

DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
VENV="$HOME/mimica-venv"
MODEL_DIR="$DIR/models"
MODEL="$MODEL_DIR/pose_landmarker_lite.task"
MODEL_URL="https://storage.googleapis.com/mediapipe-models/pose_landmarker/pose_landmarker_lite/float16/1/pose_landmarker_lite.task"
MODEL_BYTES=5777746
NETPLAN_NOVO=/etc/netplan/60-eth0-de0.yaml
NETPLAN_MAPPER=/etc/netplan/60-eth0-mapper.yaml

echo "== 1. apt e grupo video =="
sudo apt-get install -y python3-venv python3-pip v4l-utils
sudo usermod -aG video "$(id -un)"

echo "== 2. venv e mediapipe =="
if [ ! -x "$VENV/bin/python" ]; then
    python3 -m venv --system-site-packages "$VENV"
fi
"$VENV/bin/pip" install -r "$DIR/requirements-pi.txt"
if ! "$VENV/bin/python" -c "import mediapipe, cv2, numpy"; then
    echo "install: import mediapipe falhou com 0.10.18; tentando mediapipe==1.2.3" >&2
    "$VENV/bin/pip" install mediapipe==1.2.3
    if ! "$VENV/bin/python" -c "import mediapipe, cv2, numpy"; then
        echo "install: mediapipe 1.2.3 também falhou. Contingência do plano: ultralytics + yolov8n-pose (ver S12)." >&2
        exit 1
    fi
fi
"$VENV/bin/python" -c "import mediapipe; print('mediapipe', mediapipe.__version__)"

echo "== 3. modelo de pose =="
mkdir -p "$MODEL_DIR"
tamanho() { stat -c %s "$1" 2>/dev/null || echo 0; }
if [ "$(tamanho "$MODEL")" != "$MODEL_BYTES" ]; then
    curl -fL --retry 3 -o "$MODEL.tmp" "$MODEL_URL"
    mv "$MODEL.tmp" "$MODEL"
fi
if [ "$(tamanho "$MODEL")" != "$MODEL_BYTES" ]; then
    echo "install: $MODEL tem $(tamanho "$MODEL") B, esperado $MODEL_BYTES B" >&2
    exit 1
fi
echo "modelo ok: $MODEL ($MODEL_BYTES B)"

echo "== 4. rede eth0 = 10.0.0.1/24 =="
TMP="$(mktemp)"
trap 'rm -f "$TMP"' EXIT
cat > "$TMP" <<'YAML'
network:
  version: 2
  ethernets:
    eth0:
      dhcp4: false
      optional: true
      ignore-carrier: true
      addresses: [10.0.0.1/24]
YAML
mudou=0
if ! sudo cmp -s "$TMP" "$NETPLAN_NOVO" 2>/dev/null; then
    sudo install -m 600 -o root -g root "$TMP" "$NETPLAN_NOVO"
    mudou=1
fi
sudo chmod 600 "$NETPLAN_NOVO"
# valida antes de remover o arquivo antigo; se o netplan recusar, o novo sai e o antigo fica
if ! sudo netplan generate; then
    echo "install: netplan recusou $NETPLAN_NOVO; removido, rede inalterada" >&2
    sudo rm -f "$NETPLAN_NOVO"
    exit 1
fi
if [ -f "$NETPLAN_MAPPER" ]; then
    sudo rm "$NETPLAN_MAPPER"
    mudou=1
fi
if [ "$mudou" = 1 ] || ! ip -4 -o addr show eth0 | grep -q ' 10.0.0.1/24 '; then
    sudo netplan apply
fi
ip -4 -o addr show eth0 || true

echo "install: pronto. Reentre na sessão ssh para o grupo video valer."
