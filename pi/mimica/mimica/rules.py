"""Classificador por regras (referência e contingência do MLP). Só numpy."""
import numpy as np

from .features import (COTOVELO_D, COTOVELO_E, OMBRO_D, OMBRO_E, PULSO_D, PULSO_E,
                       shoulder_scale, sign_changes)

# Código de gesto = índice em features.GESTURES
NEUTRO, BRACO_ESQ, BRACO_DIR, OI, OI_ESQ, DANCA = 0, 1, 2, 3, 4, 5   # OI = mão direita da pessoa, OI_ESQ = esquerda

CONF_REGRA = 90
CONF_NEUTRO = 60
VIS_MIN = 0.5
ALTURA_BRACO = 0.20   # pulso acima do ombro por mais de 0.20*s
AMPLITUDE_OI = 0.35   # "oi": pico-a-pico do x do pulso na janela, em múltiplos de s, no mínimo
TROCAS_OI = 3         # "oi": trocas de sinal da velocidade x do pulso, no mínimo
PARADO_BRACO = 0.20   # braço levantado: pico-a-pico do x do pulso na janela abaixo de 0.20*s


def _pp_x_pulso(window_lm, pulso):
    """Pico-a-pico e trocas de sinal do x do pulso na janela, com origem no meio dos ombros
    (andar de lado não conta como mexer a mão)."""
    xs = np.array([w[pulso, 0] - (w[OMBRO_E, 0] + w[OMBRO_D, 0]) / 2.0 for w in window_lm],
                  dtype=np.float64)
    return float(xs.max() - xs.min()), sign_changes(xs)


def classify_rules(window_lm):
    """window_lm: lista de landmarks (33,3), o último é o quadro atual.

    Retorna (gesto:int, conf:int). y cresce para baixo.
    """
    lm = np.asarray(window_lm[-1], dtype=np.float64)
    s = shoulder_scale(lm)

    # pulsos visíveis: (pulso, ombro, cotovelo)
    lados = [(PULSO_E, OMBRO_E, COTOVELO_E, BRACO_ESQ, OI_ESQ), (PULSO_D, OMBRO_D, COTOVELO_D, BRACO_DIR, OI)]
    visiveis = [l for l in lados if lm[l[0], 2] >= VIS_MIN]
    if not visiveis:
        return NEUTRO, CONF_NEUTRO

    # "oi" (prioridade sobre braço): em cada pulso, mão acima do cotovelo e vai-e-vem largo em x.
    # Mesma convenção de lado dos braços (E/D da pessoa): mão direita -> OI; esquerda -> OI_ESQ; as duas -> OI.
    acenando = set()
    for pulso, _, cotovelo, _, oi in visiveis:
        if lm[pulso, 1] < lm[cotovelo, 1]:
            pp, trocas = _pp_x_pulso(window_lm, pulso)
            if trocas >= TROCAS_OI and pp >= AMPLITUDE_OI * s:
                acenando.add(oi)
    if OI in acenando:
        return OI, CONF_REGRA
    if OI_ESQ in acenando:
        return OI_ESQ, CONF_REGRA

    # braço levantado: pulso acima do ombro e mão parada (pp < 0.20*s); os dois = "danca".
    # Mão que mexe mais que isso mas não chega a "oi" (aceno fraco) fica neutro.
    levantados = [l for l in visiveis
                  if lm[l[0], 1] < lm[l[1], 1] - ALTURA_BRACO * s
                  and _pp_x_pulso(window_lm, l[0])[0] < PARADO_BRACO * s]
    if len(levantados) == 2:   # os dois braços levantados e parados
        return DANCA, CONF_REGRA
    if levantados:
        return levantados[0][3], CONF_REGRA

    return NEUTRO, CONF_NEUTRO
