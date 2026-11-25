"""Landmarks sintéticos para os testes (pessoa de frente, ombros em y=0.30, s=0.20)."""
import numpy as np

BASE = {
    0: (0.50, 0.20),    # nariz
    11: (0.60, 0.30), 12: (0.40, 0.30),   # ombros E, D
    13: (0.65, 0.45), 14: (0.35, 0.45),   # cotovelos
    15: (0.66, 0.60), 16: (0.34, 0.60),   # pulsos
    23: (0.57, 0.65), 24: (0.43, 0.65),   # quadris
}
S = 0.20  # distância entre ombros da BASE


def make_lm(**over):
    """lm (33,3) com a BASE; over: p15=(x,y) ou p15=(x,y,vis) substitui o ponto 15."""
    lm = np.zeros((33, 3))
    lm[:, 2] = 1.0
    for i, (x, y) in BASE.items():
        lm[i, 0], lm[i, 1] = x, y
    for nome, v in over.items():
        i = int(nome[1:])
        lm[i, 0], lm[i, 1] = v[0], v[1]
        if len(v) > 2:
            lm[i, 2] = v[2]
    return lm
