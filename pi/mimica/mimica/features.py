"""Features determinísticas dos landmarks de pose (sem câmera, só numpy).

"E"/"D" = esquerda/direita DA PESSOA (índices do MediaPipe Pose).
Imagem: y cresce para baixo.
"""
from collections import deque

import numpy as np

# Índices MediaPipe Pose
OMBRO_E, OMBRO_D = 11, 12
COTOVELO_E, COTOVELO_D = 13, 14
PULSO_E, PULSO_D = 15, 16
QUADRIL_E, QUADRIL_D = 23, 24

# Ordem dos 8 pontos usados nas features
PONTOS = [OMBRO_E, OMBRO_D, COTOVELO_E, COTOVELO_D, PULSO_E, PULSO_D, QUADRIL_E, QUADRIL_D]

# Índices 0..5 = código de rede (byte `gesture` do AJG1)
GESTURES = ["neutro", "braco_esq", "braco_dir", "oi", "oi_esq", "danca"]   # oi = mão direita da pessoa, oi_esq = esquerda; danca = os dois braços levantados

N_FRAME = 18   # 16 coordenadas + visibilidade dos dois pulsos
N_WINDOW = 38  # média (18) + desvio-padrão (18) + trocas de sinal (2)

# Posição do x de cada pulso no vetor de 18 features (pontos intercalados x,y)
_X_PULSO_E = 2 * PONTOS.index(PULSO_E)
_X_PULSO_D = 2 * PONTOS.index(PULSO_D)

_TROCAS = [(OMBRO_E, OMBRO_D), (COTOVELO_E, COTOVELO_D), (PULSO_E, PULSO_D), (QUADRIL_E, QUADRIL_D)]

_ESPELHO = {"braco_esq": "braco_dir", "braco_dir": "braco_esq", "oi": "oi_esq", "oi_esq": "oi"}  # neutro e danca são simétricos


def shoulder_scale(lm):
    """Distância entre ombros (escala do corpo), no mínimo 1e-3."""
    s = float(np.hypot(lm[OMBRO_E, 0] - lm[OMBRO_D, 0], lm[OMBRO_E, 1] - lm[OMBRO_D, 1]))
    return max(s, 1e-3)


def frame_features(lm):
    """lm (33,3) [x, y, visibility] -> vetor (18,).

    Origem = ponto médio dos ombros; escala = distância entre ombros.
    16 valores (x,y) normalizados dos 8 pontos + visibilidade dos pulsos 15 e 16.
    """
    lm = np.asarray(lm, dtype=np.float64)
    ox = (lm[OMBRO_E, 0] + lm[OMBRO_D, 0]) / 2.0
    oy = (lm[OMBRO_E, 1] + lm[OMBRO_D, 1]) / 2.0
    s = shoulder_scale(lm)
    f = np.empty(N_FRAME, dtype=np.float64)
    for k, p in enumerate(PONTOS):
        f[2 * k] = (lm[p, 0] - ox) / s
        f[2 * k + 1] = (lm[p, 1] - oy) / s
    f[16] = lm[PULSO_E, 2]
    f[17] = lm[PULSO_D, 2]
    return f


def sign_changes(values):
    """Número de trocas de sinal da velocidade (diferença) de uma série.

    Velocidade nula não conta como sinal: é ignorada.
    """
    n = 0
    anterior = 0
    for d in np.diff(np.asarray(values, dtype=np.float64)):
        sg = int(d > 0) - int(d < 0)
        if sg == 0:
            continue
        if anterior and sg != anterior:
            n += 1
        anterior = sg
    return n


class WindowFeatures:
    """Janela deslizante de W quadros -> vetor (38,).

    Antes de encher, a janela é preenchida repetindo o primeiro quadro.
    """

    def __init__(self, W=10):
        self.W = W
        self._buf = deque(maxlen=W)

    def reset(self):
        self._buf.clear()

    def push(self, f18):
        f18 = np.asarray(f18, dtype=np.float64)
        if not self._buf:
            for _ in range(self.W):
                self._buf.append(f18)
        else:
            self._buf.append(f18)
        m = np.stack(self._buf)
        return np.concatenate([
            m.mean(axis=0),
            m.std(axis=0),
            [sign_changes(m[:, _X_PULSO_E]), sign_changes(m[:, _X_PULSO_D])],
        ])


def mirror(lm):
    """Espelha os landmarks (x' = 1-x) e troca os pares esquerda/direita."""
    out = np.array(lm, dtype=np.float64, copy=True)
    out[:, 0] = 1.0 - out[:, 0]
    for a, b in _TROCAS:
        out[[a, b]] = out[[b, a]]
    return out


def mirror_label(label):
    """Rótulo (nome) espelhado: braco_esq <-> braco_dir e oi <-> oi_esq; neutro igual."""
    return _ESPELHO.get(label, label)
