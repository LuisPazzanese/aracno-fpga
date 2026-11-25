"""Classificador por regras (referência e contingência do MLP). Só numpy."""
import numpy as np

from .features import (COTOVELO_D, COTOVELO_E, OMBRO_D, OMBRO_E, PULSO_D, PULSO_E,
                       shoulder_scale, sign_changes)

# Código de gesto = índice em features.GESTURES
NEUTRO, BRACO_ESQ, BRACO_DIR, OI = 0, 1, 2, 3

CONF_REGRA = 90
CONF_NEUTRO = 60
VIS_MIN = 0.5
ALTURA_BRACO = 0.20   # pulso acima do ombro por mais de 0.20*s
AMPLITUDE_OI = 0.30   # pico-a-pico do x do pulso, em múltiplos de s
TROCAS_OI = 2


def classify_rules(window_lm):
    """window_lm: lista de landmarks (33,3), o último é o quadro atual.

    Retorna (gesto:int, conf:int). y cresce para baixo.
    """
    lm = np.asarray(window_lm[-1], dtype=np.float64)
    s = shoulder_scale(lm)

    # pulsos visíveis: (pulso, ombro, cotovelo)
    lados = [(PULSO_E, OMBRO_E, COTOVELO_E, BRACO_ESQ), (PULSO_D, OMBRO_D, COTOVELO_D, BRACO_DIR)]
    visiveis = [l for l in lados if lm[l[0], 2] >= VIS_MIN]
    if not visiveis:
        return NEUTRO, CONF_NEUTRO

    # "oi": no pulso mais alto, mão acima do cotovelo e vai-e-vem em x (prioridade sobre braço)
    pulso, _, cotovelo, _ = min(visiveis, key=lambda l: lm[l[0], 1])
    if lm[pulso, 1] < lm[cotovelo, 1]:
        xs = np.array([w[pulso, 0] for w in window_lm], dtype=np.float64)
        if sign_changes(xs) >= TROCAS_OI and (xs.max() - xs.min()) >= AMPLITUDE_OI * s:
            return OI, CONF_REGRA

    # braço levantado: pulso acima do ombro; se ambos, o de pulso mais alto
    levantados = [l for l in visiveis if lm[l[0], 1] < lm[l[1], 1] - ALTURA_BRACO * s]
    if levantados:
        return min(levantados, key=lambda l: lm[l[0], 1])[3], CONF_REGRA

    return NEUTRO, CONF_NEUTRO
