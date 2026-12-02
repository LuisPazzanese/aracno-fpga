#!/usr/bin/env python3
"""Mímica no Pi: câmera -> pose -> gesto -> UDP para a DE0 (+ preview). Ver README.md e S12."""
import argparse
import os
import signal
import sys
import time
from collections import Counter, deque

QUI = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, QUI)

from mimica.features import GESTURES, WindowFeatures, frame_features  # noqa: E402
from mimica.protocol import status_texto  # noqa: E402

NEUTRO = 0
CONF_NEUTRO = 60
CONF_MIN = 70       # abaixo disso o gesto suavizado vira neutro
VOTOS = 3           # suavização: voto majoritário das últimas 3 predições (menos latência que 5)
JANELA = 10


def suavizar(historico):
    """Voto majoritário (empate: o mais recente) e conf = média das conf dos votos vencedores."""
    cont = Counter(g for g, _ in historico)
    melhor = max(cont.values())
    gesto = next(g for g, _ in reversed(historico) if cont[g] == melhor)
    confs = [c for g, c in historico if g == gesto]
    conf = int(round(sum(confs) / len(confs)))
    if conf < CONF_MIN:
        return NEUTRO, CONF_NEUTRO
    return gesto, conf


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--classifier", choices=["rules", "mlp"], default=None,
                    help="padrão: mlp se o --model existir, senão rules")
    ap.add_argument("--model", default=os.path.join(QUI, "model", "mlp.npz"))
    ap.add_argument("--pose-model", default=os.path.join(QUI, "models", "pose_landmarker_lite.task"))
    ap.add_argument("--de0", default="10.0.0.2")
    ap.add_argument("--port", type=int, default=5600)
    ap.add_argument("--preview", type=int, default=8080, help="porta HTTP do preview (0 desliga)")
    ap.add_argument("--no-send", action="store_true")
    ap.add_argument("--width", type=int, default=640)
    ap.add_argument("--height", type=int, default=480)
    ap.add_argument("--rotate", type=int, choices=[0, 180], default=0)
    ap.add_argument("--dev", default=None, help="nó V4L2 (padrão: descobre a R200)")
    ap.add_argument("--pessoas", type=int, choices=[1, 2, 3], default=1,
                    help="pessoas detectadas por quadro (segue a maior); 2 ou 3 custam metade do fps no Pi 4")
    ap.add_argument("--det-every", type=int, default=1,
                    help="detecta a pose a cada N quadros (repete a última nos outros)")
    args = ap.parse_args()

    classifier = args.classifier or ("mlp" if os.path.exists(args.model) else "rules")
    mlp = None
    if classifier == "mlp":
        from mimica.mlp import MlpClassifier
        mlp = MlpClassifier.load(args.model)
    else:
        from mimica.rules import classify_rules
    print("run: classificador=%s de0=%s:%d preview=%d" % (classifier, args.de0, args.port, args.preview))

    from mimica.camera import Camera
    from mimica.pose import PoseEstimator, escolher_maior
    cam = Camera(args.dev, args.width, args.height, rotate180=args.rotate == 180)
    print("run: câmera %s %dx%d" % (cam.dev, args.width, args.height))
    pose = PoseEstimator(args.pose_model, num_poses=args.pessoas)

    sender = None
    if not args.no_send:
        from mimica.sender import UdpSender
        sender = UdpSender(args.de0, args.port, hz=10)

    preview = None
    if args.preview:
        from mimica.preview import PreviewServer, annotate
        try:
            preview = PreviewServer(args.preview)
        except OSError as e:
            print("run: preview indisponível (porta %d: %s)" % (args.preview, e))

    def parar(*_):
        raise KeyboardInterrupt
    signal.signal(signal.SIGTERM, parar)

    lm_janela = deque(maxlen=JANELA)
    wf = WindowFeatures(JANELA)
    historico = deque(maxlen=VOTOS)
    lm = None
    outros = []
    gesto, conf, visto = NEUTRO, CONF_NEUTRO, False
    fps = 0.0
    t_ant = time.monotonic()
    t_rel = t_ant
    n_quadros = 0
    n_nulos = 0
    i = 0

    try:
        while True:
            frame = cam.read()
            if frame is None:
                n_nulos += 1
                if n_nulos > 300:
                    print("run: câmera sem quadros; saindo")
                    return 2
                time.sleep(0.01)
                continue
            n_nulos = 0

            if i % max(1, args.det_every) == 0:
                poses = pose.detect_todas(frame)
                k = escolher_maior(poses, frame.shape[1], frame.shape[0])
                lm = None if k is None else poses[k]
                outros = [p for j, p in enumerate(poses) if j != k]
            i += 1

            if lm is None:
                gesto, conf, visto = NEUTRO, CONF_NEUTRO, False
                lm_janela.clear()
                wf.reset()
                historico.clear()
            else:
                visto = True
                lm_janela.append(lm)
                if mlp is not None:
                    pred = mlp.predict(wf.push(frame_features(lm)))
                else:
                    pred = classify_rules(list(lm_janela))
                historico.append(pred)
                gesto, conf = suavizar(historico)

            agora = time.monotonic()
            dt = agora - t_ant
            t_ant = agora
            if dt > 0:
                fps = 1.0 / dt if fps == 0.0 else 0.9 * fps + 0.1 / dt
            n_quadros += 1

            if sender is not None:
                sender.send(gesto, conf, visto)
            st = sender.last_status() if sender is not None else None
            de0 = status_texto(st, sender.status_age() if sender is not None else None)

            if preview is not None:
                texto = "%s %d%% | %.1f fps | DE0: %s" % (GESTURES[gesto], conf, fps, de0)
                preview.update(annotate(frame, lm, texto, outros))

            if agora - t_rel >= 5.0:
                print("fps=%.1f gesto=%s conf=%d de0=%s" % (n_quadros / (agora - t_rel), GESTURES[gesto], conf, de0),
                      flush=True)
                t_rel, n_quadros = agora, 0
    except KeyboardInterrupt:
        pass
    finally:
        if sender is not None:
            for _ in range(3):  # a DE0 abaixa a pata mesmo sem esperar o timeout do link
                sender.send(NEUTRO, CONF_NEUTRO, False, force=True)
                time.sleep(0.05)
            sender.close()
        if preview is not None:
            preview.close()
        pose.close()
        cam.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
