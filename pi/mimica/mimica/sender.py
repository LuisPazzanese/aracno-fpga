"""Emissor UDP dos gestos (AJG1) e leitor não bloqueante do status (AJS1)."""
import socket
import time

from .protocol import pack_gesture, unpack_status

PORTA_GESTO = 5600
PORTA_STATUS = 5601


class UdpSender:
    def __init__(self, ip="10.0.0.2", port=PORTA_GESTO, hz=10, status_port=PORTA_STATUS):
        self.addr = (ip, port)
        self.period = 1.0 / hz
        self.seq = 0          # o primeiro pacote enviado leva seq 1; só cresce
        self.erros = 0
        self._ultimo = None   # instante monotônico do último envio
        self._status = None
        self._status_t = None  # instante monotônico do último AJS1 válido
        self._tx = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self._rx = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self._rx.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self._rx.setblocking(False)
        try:
            self._rx.bind(("", status_port))
        except OSError as e:
            print("sender: sem status da DE0 (porta %d: %s)" % (status_port, e))
            self._rx.close()
            self._rx = None

    def send(self, gesture, conf, person_seen, force=False):
        """Envia um AJG1 se já passou 1/hz desde o último (ou com force). Retorna True se enviou."""
        self._drain()
        agora = time.monotonic()
        if not force and self._ultimo is not None and agora - self._ultimo < self.period:
            return False
        self._ultimo = agora
        self.seq += 1
        pkt = pack_gesture(self.seq, int(gesture), int(conf), 1 if person_seen else 0)
        try:
            self._tx.sendto(pkt, self.addr)
        except OSError:
            # cabo solto / rede fora: a DE0 perde o link sozinha (1 s) e abaixa a pata
            self.erros += 1
            return False
        return True

    def _drain(self):
        if self._rx is None:
            return
        while True:
            try:
                dados, _ = self._rx.recvfrom(64)
            except (BlockingIOError, InterruptedError):
                return
            except OSError:
                return
            try:
                self._status = unpack_status(dados)
                self._status_t = time.monotonic()
            except ValueError:
                pass

    def last_status(self):
        """Último (seq, pose, motion, linked) recebido da DE0, ou None."""
        self._drain()
        return self._status

    def status_age(self):
        """Segundos desde o último AJS1 válido, ou None se nunca chegou um."""
        self._drain()
        return None if self._status_t is None else time.monotonic() - self._status_t

    def close(self):
        self._tx.close()
        if self._rx is not None:
            self._rx.close()
