#!/bin/sh
# Rede da DE0 para a mímica (S13): IP fixo 10.0.0.2/24 na eth0; o Pi fica em 10.0.0.1.
# Sem gateway: a internet do Pi segue pelo wlan0. Tudo pela UART (tools/uart.py).
# Uso: tools/board-net.sh [status|up|persist|restore]
#   status   (padrão) mostra /etc/network/interfaces e `ifconfig eth0`
#   up       não persistente: ifconfig eth0 10.0.0.2/24 (rodar a cada boot da placa)
#   persist  troca `iface eth0 inet dhcp` por IP fixo em /etc/network/interfaces
#            (guarda .orig na 1ª vez); sai com 1 se a linha dhcp não existir
#   restore  volta /etc/network/interfaces.orig
set -eu
cd "$(dirname "$0")/.."
U="python3 tools/uart.py"
F=/etc/network/interfaces
case "${1:-status}" in
  status)
    $U run "cat $F 2>&1; ifconfig eth0"
    ;;
  up)
    $U run "ifconfig eth0 10.0.0.2 netmask 255.255.255.0 up; ifconfig eth0"
    ;;
  persist)
    # uart.py não propaga o código de saída da placa: a checagem devolve só a contagem.
    n=$($U run "grep -c '^iface eth0 inet dhcp[[:space:]]*\$' $F 2>/dev/null" | tr -d '\r[:space:]')
    if [ "$n" != 1 ]; then
      echo "board-net: /etc/network/interfaces sem 'iface eth0 inet dhcp'; use 'up' a cada boot" >&2
      exit 1
    fi
    $U run "[ -f $F.orig ] || cp -p $F $F.orig; awk '/^iface eth0 inet dhcp[[:space:]]*\$/ { print \"iface eth0 inet static\"; print \"\\taddress 10.0.0.2\"; print \"\\tnetmask 255.255.255.0\"; next } { print }' $F > $F.new && mv $F.new $F; sync; ifdown eth0; ifup eth0; cat $F; ifconfig eth0" 
    ;;
  restore)
    $U run "if [ -f $F.orig ]; then cp $F.orig $F; else echo 'board-net: sem $F.orig'; fi; sync; ifdown eth0; ifup eth0; ifconfig eth0"
    ;;
  *) echo "uso: $0 [status|up|persist|restore]" >&2; exit 2 ;;
esac
