#!/usr/bin/env python3
"""Grava landmarks de um gesto em data/<sessao>_<pessoa>_<rotulo>.csv (rodar no Pi). Ver README.md."""
import argparse
import os
import sys
import time

QUI = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, QUI)

from mimica.features import GESTURES  # noqa: E402

CONTAGEM_S = 3


def sem_sublinhado(valor):
    if not valor or "_" in valor or "/" in valor:
        raise argparse.ArgumentTypeError("sem '_' nem '/' (o nome do arquivo é sessao_pessoa_rotulo.csv)")
    return valor


def cabecalho():
    cols = ["ts_ms"]
    for k in range(33):
        cols += ["x%d" % k, "y%d" % k, "v%d" % k]
    return ",".join(cols)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--label", required=True, choices=GESTURES)
    ap.add_argument("--seconds", type=float, default=60)
    ap.add_argument("--session", required=True, type=sem_sublinhado)
    ap.add_argument("--person", required=True, type=sem_sublinhado)
    ap.add_argument("--rotate", type=int, choices=[0, 180], default=0)
    ap.add_argument("--width", type=int, default=640)
    ap.add_argument("--height", type=int, default=480)
    ap.add_argument("--dev", default=None)
    ap.add_argument("--pose-model", default=os.path.join(QUI, "models", "pose_landmarker_lite.task"))
    ap.add_argument("--preview", type=int, default=8080, help="porta HTTP do preview (0 desliga)")
    args = ap.parse_args()

    from mimica.camera import Camera
    from mimica.pose import PoseEstimator
    cam = Camera(args.dev, args.width, args.height, rotate180=args.rotate == 180)
    pose = PoseEstimator(args.pose_model)
    preview = None
    if args.preview:
        from mimica.preview import PreviewServer
        try:
            preview = PreviewServer(args.preview)
        except OSError as e:
            print("record: preview indisponível (porta %d: %s)" % (args.preview, e))
    if preview is not None:
        from mimica.preview import annotate

    pasta = os.path.join(QUI, "data")
    os.makedirs(pasta, exist_ok=True)
    caminho = os.path.join(pasta, "%s_%s_%s.csv" % (args.session, args.person, args.label))
    if os.path.exists(caminho):
        print("record: sobrescrevendo %s" % caminho)

    def mostrar(frame, lm, texto):
        if preview is not None:
            preview.update(annotate(frame, lm, texto))

    gravados = 0
    t_ini = None
    try:
        # contagem regressiva no preview (sem gravar)
        t0 = time.monotonic()
        while time.monotonic() - t0 < CONTAGEM_S:
            frame = cam.read()
            if frame is None:
                continue
            falta = CONTAGEM_S - int(time.monotonic() - t0)
            mostrar(frame, None, "gravando '%s' em %d..." % (args.label, falta))
        print("record: gravando %s por %.0f s" % (args.label, args.seconds), flush=True)

        with open(caminho, "w") as f:
            f.write(cabecalho() + "\n")
            t_ini = time.monotonic()
            while time.monotonic() - t_ini < args.seconds:
                frame = cam.read()
                if frame is None:
                    continue
                lm = pose.detect(frame)
                dt = time.monotonic() - t_ini
                if lm is not None:
                    vals = ",".join("%.6f" % v for v in lm.reshape(-1))
                    f.write("%d,%s\n" % (int(dt * 1000), vals))
                    gravados += 1
                mostrar(frame, lm, "REC %s %.0f/%.0f s  quadros=%d%s" % (
                    args.label, dt, args.seconds, gravados, "" if lm is not None else "  (sem pessoa)"))
    except KeyboardInterrupt:
        print("record: interrompido")
    finally:
        if preview is not None:
            preview.close()
        pose.close()
        cam.close()

    dur = (time.monotonic() - t_ini) if t_ini else 0.0
    print("record: %d quadros em %.1f s (%.1f fps) -> %s" % (gravados, dur, gravados / dur if dur else 0.0, caminho))
    return 0


if __name__ == "__main__":
    sys.exit(main())
