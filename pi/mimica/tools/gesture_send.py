#!/usr/bin/env python3
"""Envia gestos AJG1 à DE0 (S13) sem câmera, para o lab; mostra os status AJS1 recebidos.

Uso: gesture_send.py --de0 10.0.0.2 [--port 5600] braco_dir:3 oi:2 oi_esq:2 neutro:2 sem_pessoa:20 ...
Cada argumento é gesto:segundos (gesto = neutro | braco_esq | braco_dir | oi | oi_esq | danca), enviado a 10 Hz com conf 90 e
flags 1 (pessoa vista); `sem_pessoa:N` envia N s de pacotes sem pessoa (flags 0, gesto 0, conf 0: o Pi não vê ninguém;
serve para o standby da aranha, que deita depois de --dorme-s sem pessoa). `seq` começa em 1. Só stdlib; roda no Pi ou no PC.

Protocolo (12 B, little-endian):
  AJG1: b"AJG1" + <IBBBB (seq, gesto, conf, flags, reservado=0)
  AJS1: b"AJS1" + <IBBBB (seq ecoado, pose, motion, linked, 0), recebido na porta 5601
       pose: 0 em pé, 1 pata esq no ar, 2 pata dir no ar, 3 dormindo, 4 acordando, 5 deitando
O instante do último pacote enviado é impresso ao sair, inclusive por Ctrl-C (compare com o `now_ms` do log da placa).
"""
import argparse
import select
import socket
import struct
import sys
import time

GESTURES = ["neutro", "braco_esq", "braco_dir", "oi", "oi_esq", "danca"]   # índice = código de rede; oi = mão DIREITA acenando, oi_esq = mão ESQUERDA
NO_PERSON = "sem_pessoa"   # não é um gesto: pacote sem pessoa (flags 0, gesto 0, conf 0)
POSES = ["em_pe", "pata_esq_no_ar", "pata_dir_no_ar", "dormindo", "acordando", "deitando"]
# Ordem de motor::Motion em firmware/src/motor/spider.h
MOTIONS = ["M_NONE", "M_STAND", "M_FORWARD", "M_BACKWARD", "M_ROTATE_L", "M_ROTATE_R", "M_TILT_F", "M_TILT_B",
           "M_TILT_L", "M_TILT_R", "M_TILT_N", "M_CROUCH", "M_LUNGE", "M_SLEEP_POSE", "M_ZERO", "M_LIE",
           "M_RAISE_RF", "M_RAISE_LF", "M_WAVE", "M_LOWER_LF", "M_WAVE_LF", "M_LOWER_RF", "M_LIE_DOWN", "M_DANCE"]
STATUS_PORT = 5601
PERIOD = 0.1   # 10 Hz


def stamp(t):
    return time.strftime("%H:%M:%S", time.localtime(t)) + ".%03d" % int((t % 1) * 1000)


def parse_plan(items):
    plan = []
    for it in items:
        name, sep, secs = it.partition(":")
        if (name not in GESTURES and name != NO_PERSON) or not sep:
            raise SystemExit("argumento inválido '%s': use gesto:segundos (gestos: %s, %s)" % (it, ", ".join(GESTURES), NO_PERSON))
        try:
            s = float(secs)
        except ValueError:
            raise SystemExit("segundos inválidos em '%s'" % it)
        if s <= 0:
            raise SystemExit("segundos devem ser > 0 em '%s'" % it)
        plan.append((name, s))
    return plan


def drain_status(rx):
    while True:
        r, _, _ = select.select([rx], [], [], 0)
        if not r:
            return
        data, addr = rx.recvfrom(64)
        now = time.time()
        if len(data) != 12 or data[:4] != b"AJS1":
            print("%s status ignorado (%d B de %s)" % (stamp(now), len(data), addr[0]))
            continue
        seq, pose, motion, linked, _ = struct.unpack("<IBBBB", data[4:])
        pn = POSES[pose] if pose < len(POSES) else "?%d" % pose
        mn = MOTIONS[motion] if motion < len(MOTIONS) else "?%d" % motion
        print("%s AJS1 seq=%d pose=%s motion=%s linked=%d" % (stamp(now), seq, pn, mn, linked))
        sys.stdout.flush()


def main():
    ap = argparse.ArgumentParser(description="Envia gestos AJG1 à DE0 e mostra os status AJS1.")
    ap.add_argument("--de0", default="10.0.0.2", help="IP da DE0 (padrão 10.0.0.2)")
    ap.add_argument("--port", type=int, default=5600, help="porta UDP da DE0 (padrão 5600)")
    ap.add_argument("plan", nargs="+", metavar="gesto:segundos")
    args = ap.parse_args()
    plan = parse_plan(args.plan)

    tx = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    rx = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    rx.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    try:
        rx.bind(("", STATUS_PORT))
    except OSError as e:
        print("aviso: não consegui escutar a porta %d (%s); sem status AJS1" % (STATUS_PORT, e))
        rx.close()
        rx = None

    seq = 0
    last_sent = None
    try:
        for name, secs in plan:
            code, conf, flags = (0, 0, 0) if name == NO_PERSON else (GESTURES.index(name), 90, 1)
            print("%s gesto=%s por %.1f s" % (stamp(time.time()), name, secs))
            sys.stdout.flush()
            t_end = time.monotonic() + secs
            nxt = time.monotonic()
            while time.monotonic() < t_end:
                seq += 1
                tx.sendto(b"AJG1" + struct.pack("<IBBBB", seq, code, conf, flags, 0), (args.de0, args.port))
                last_sent = time.time()
                nxt += PERIOD
                while True:
                    wait = nxt - time.monotonic()
                    if wait <= 0:
                        break
                    if rx is not None:
                        r, _, _ = select.select([rx], [], [], wait)
                        if r:
                            drain_status(rx)
                    else:
                        time.sleep(wait)
    except KeyboardInterrupt:
        print()
    finally:
        if last_sent is not None:
            print("%s último pacote enviado (seq=%d)" % (stamp(last_sent), seq))
        else:
            print("nenhum pacote enviado")
    return 0


if __name__ == "__main__":
    sys.exit(main())
