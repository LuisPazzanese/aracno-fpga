"""Captura V4L2 da cor da R200 (YUYV). cv2 só é importado ao abrir a câmera.

Descoberta do nó: `v4l2-ctl --list-devices`; vale o bloco cujo nome contém "RealSense".
A R200 expõe vários nós /dev/videoN (profundidade, IR, cor, metadados) e a numeração
muda entre boots; por isso cada nó do bloco é testado em ordem e fica o primeiro que
(a) aceita YUYV na resolução pedida (leitura de volta do formato) e (b) entrega um quadro
BGR com a resolução pedida. Nós de profundidade (Z16) ou metadados falham em (a).
`--dev` força um nó e dispensa a descoberta.
"""
import subprocess

DEV_PADRAO = "/dev/video4"  # onde a cor da R200 estava na medição de 2026-11-06


def parse_v4l2_devices(texto):
    """Saída do `v4l2-ctl --list-devices` -> [(nome, [/dev/videoN, ...])] na ordem do texto."""
    blocos = []
    for linha in texto.splitlines():
        if not linha.strip():
            continue
        if not linha[0].isspace():
            blocos.append((linha.strip().rstrip(":"), []))
        elif blocos and linha.strip().startswith("/dev/video"):
            blocos[-1][1].append(linha.strip())
    return blocos


def find_realsense_nodes():
    """Nós /dev/videoN dos blocos RealSense, na ordem em que o v4l2-ctl os lista."""
    try:
        saida = subprocess.run(["v4l2-ctl", "--list-devices"], capture_output=True,
                               text=True, timeout=10).stdout
    except (OSError, subprocess.SubprocessError):
        return []
    nos = []
    for nome, devs in parse_v4l2_devices(saida):
        if "realsense" in nome.lower():
            nos.extend(d for d in devs if d not in nos)
    return nos


def _fourcc_texto(v):
    return "".join(chr((int(v) >> (8 * i)) & 0xFF) for i in range(4))


class Camera:
    def __init__(self, dev=None, w=640, h=480, rotate180=False):
        import cv2
        self._cv2 = cv2
        self.w, self.h, self.rotate180 = w, h, rotate180
        candidatos = [dev] if dev else (find_realsense_nodes() or [DEV_PADRAO])
        self._cap = None
        for d in candidatos:
            cap = self._abrir(d)
            if cap is not None:
                self._cap, self.dev = cap, d
                break
        if self._cap is None:
            print("camera: não abriu %s" % (dev or ", ".join(candidatos)))
            raise SystemExit(2)

    def _abrir(self, dev):
        cv2 = self._cv2
        cap = cv2.VideoCapture(dev, cv2.CAP_V4L2)
        if not cap.isOpened():
            cap.release()
            return None
        cap.set(cv2.CAP_PROP_FOURCC, cv2.VideoWriter_fourcc(*"YUYV"))
        cap.set(cv2.CAP_PROP_FRAME_WIDTH, self.w)
        cap.set(cv2.CAP_PROP_FRAME_HEIGHT, self.h)
        cap.set(cv2.CAP_PROP_BUFFERSIZE, 1)
        if (_fourcc_texto(cap.get(cv2.CAP_PROP_FOURCC)) != "YUYV"
                or int(cap.get(cv2.CAP_PROP_FRAME_WIDTH)) != self.w
                or int(cap.get(cv2.CAP_PROP_FRAME_HEIGHT)) != self.h):
            cap.release()
            return None
        for _ in range(10):  # os primeiros quadros podem vir vazios
            ok, frame = cap.read()
            if ok and frame is not None and frame.shape[:2] == (self.h, self.w):
                return cap
        cap.release()
        return None

    def read(self):
        """Quadro BGR (h,w,3) ou None."""
        ok, frame = self._cap.read()
        if not ok or frame is None:
            return None
        if self.rotate180:
            frame = self._cv2.rotate(frame, self._cv2.ROTATE_180)
        return frame

    def close(self):
        self._cap.release()
