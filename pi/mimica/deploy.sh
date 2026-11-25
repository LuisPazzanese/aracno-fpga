#!/usr/bin/env bash
# Envia pi/mimica/ do PC para ~/mimica/ no Pi (aracno-pi).
# Sem --delete: ~/mimica/models/ (modelo de pose) e ~/mimica/data/ gravados no Pi ficam intactos.
# Para trazer os CSV gravados de volta: rsync -a aracno-pi:~/mimica/data/ pi/mimica/data/
set -euo pipefail
DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
HOST="${1:-aracno-pi}"
rsync -a --exclude .venv --exclude __pycache__ --exclude models/ "$DIR"/ "$HOST":~/mimica/
echo "deploy: $DIR -> $HOST:~/mimica/"
