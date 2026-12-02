"""Preview ao vivo: servidor MJPEG do último quadro anotado (câmera + esqueleto + gesto)."""
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

from .features import COTOVELO_D, COTOVELO_E, OMBRO_D, OMBRO_E, PULSO_D, PULSO_E, QUADRIL_D, QUADRIL_E

NARIZ = 0
# linhas entre os 8 pontos usados (+ nariz ligado aos dois ombros)
LINHAS = [(OMBRO_E, OMBRO_D), (OMBRO_E, COTOVELO_E), (COTOVELO_E, PULSO_E),
          (OMBRO_D, COTOVELO_D), (COTOVELO_D, PULSO_D),
          (OMBRO_E, QUADRIL_E), (OMBRO_D, QUADRIL_D), (QUADRIL_E, QUADRIL_D),
          (NARIZ, OMBRO_E), (NARIZ, OMBRO_D)]
PONTOS_DESENHO = [NARIZ, OMBRO_E, OMBRO_D, COTOVELO_E, COTOVELO_D, PULSO_E, PULSO_D, QUADRIL_E, QUADRIL_D]
VIS_DESENHO = 0.3
COR_OUTROS = (150, 150, 150)   # BGR; pessoas que não estão sendo seguidas

_PAGINA = (b"<!doctype html><html><head><meta charset='utf-8'><title>aracno mimica</title></head>"
           b"<body style='margin:0;background:#000'>"
           b"<img src='/stream' style='display:block;margin:auto;max-width:100%;height:100vh'>"
           b"</body></html>")


def _esqueleto(frame_bgr, lm, cor_linha, cor_ponto):
    import cv2
    h, w = frame_bgr.shape[:2]

    def pt(i):
        return int(lm[i, 0] * w), int(lm[i, 1] * h)
    for a, b in LINHAS:
        if lm[a, 2] >= VIS_DESENHO and lm[b, 2] >= VIS_DESENHO:
            cv2.line(frame_bgr, pt(a), pt(b), cor_linha, 2)
    for i in PONTOS_DESENHO:
        if lm[i, 2] >= VIS_DESENHO:
            cv2.circle(frame_bgr, pt(i), 4, cor_ponto, -1)


def annotate(frame_bgr, lm, texto, outros=()):
    """Desenha os esqueletos e a linha de texto no quadro, no lugar.

    lm = pessoa seguida (verde); outros = demais pessoas detectadas (cinza).
    """
    import cv2
    h, w = frame_bgr.shape[:2]
    for o in outros:
        _esqueleto(frame_bgr, o, COR_OUTROS, COR_OUTROS)
    if lm is not None:
        _esqueleto(frame_bgr, lm, (0, 255, 0), (0, 0, 255))
    cv2.rectangle(frame_bgr, (0, 0), (w, 26), (0, 0, 0), -1)
    cv2.putText(frame_bgr, texto, (6, 19), cv2.FONT_HERSHEY_SIMPLEX, 0.55, (255, 255, 255), 1, cv2.LINE_AA)
    return frame_bgr


class _Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_GET(self):
        if self.path in ("/", "/index.html"):
            self.send_response(200)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header("Content-Length", str(len(_PAGINA)))
            self.end_headers()
            self.wfile.write(_PAGINA)
        elif self.path == "/stream":
            self._stream()
        else:
            self.send_error(404)

    def _stream(self):
        srv = self.server
        self.send_response(200)
        self.send_header("Content-Type", "multipart/x-mixed-replace; boundary=frame")
        self.send_header("Cache-Control", "no-cache")
        self.end_headers()
        visto = -1
        try:
            while not srv.parando:
                jpg, n = srv.preview.snapshot()
                if jpg is None or n == visto:
                    time.sleep(0.03)
                    continue
                visto = n
                self.wfile.write(b"--frame\r\nContent-Type: image/jpeg\r\nContent-Length: %d\r\n\r\n" % len(jpg))
                self.wfile.write(jpg)
                self.wfile.write(b"\r\n")
        except (BrokenPipeError, ConnectionResetError, ConnectionAbortedError):
            pass


class PreviewServer:
    def __init__(self, port=8080):
        self._lock = threading.Lock()
        self._jpg = None
        self._n = 0
        self._httpd = ThreadingHTTPServer(("", port), _Handler)
        self._httpd.daemon_threads = True
        self._httpd.parando = False
        self._httpd.preview = self
        self._thread = threading.Thread(target=self._httpd.serve_forever, daemon=True)
        self._thread.start()

    def update(self, frame_bgr):
        """Publica o quadro (thread-safe); codifica em JPEG fora do lock."""
        import cv2
        ok, buf = cv2.imencode(".jpg", frame_bgr, [cv2.IMWRITE_JPEG_QUALITY, 80])
        if not ok:
            return
        with self._lock:
            self._jpg = buf.tobytes()
            self._n += 1

    def snapshot(self):
        with self._lock:
            return self._jpg, self._n

    def close(self):
        self._httpd.parando = True
        self._httpd.shutdown()
        self._httpd.server_close()
