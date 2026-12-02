import math
import unittest

from mimica.rules import BRACO_DIR, BRACO_ESQ, NEUTRO, DANCA, OI, OI_ESQ, classify_rules
from synth import S, make_lm


def acenando(pulso="p16", y=0.35, x0=0.34, amp=0.05, n=10):
    """Janela com o pulso indo e voltando em x (zigue-zague)."""
    return [make_lm(**{pulso: (x0 + (amp if k % 2 else -amp), y)}) for k in range(n)]


class TestRules(unittest.TestCase):
    def test_parado_e_neutro(self):
        self.assertEqual(classify_rules([make_lm()] * 10), (NEUTRO, 60))

    def test_braco_esq(self):
        self.assertEqual(classify_rules([make_lm(p15=(0.66, 0.10))] * 10), (BRACO_ESQ, 90))

    def test_braco_dir(self):
        self.assertEqual(classify_rules([make_lm(p16=(0.34, 0.10))] * 10), (BRACO_DIR, 90))

    def test_limiar_de_altura_0_20_s(self):
        # ombro em y=0.30; limiar = 0.30 - 0.20*S = 0.26
        self.assertEqual(classify_rules([make_lm(p15=(0.66, 0.27))])[0], NEUTRO)
        self.assertEqual(classify_rules([make_lm(p15=(0.66, 0.25))])[0], BRACO_ESQ)
        self.assertAlmostEqual(0.30 - 0.20 * S, 0.26)

    def test_dois_bracos_parados_e_danca(self):
        self.assertEqual(classify_rules([make_lm(p15=(0.66, 0.10), p16=(0.34, 0.05))] * 10), (DANCA, 90))
        self.assertEqual(classify_rules([make_lm(p15=(0.66, 0.05), p16=(0.34, 0.10))] * 10), (DANCA, 90))

    def test_so_um_braco_nao_e_danca(self):
        self.assertEqual(classify_rules([make_lm(p15=(0.66, 0.10), p16=(0.34, 0.27))] * 10)[0], BRACO_ESQ)
        self.assertEqual(classify_rules([make_lm(p16=(0.34, 0.10))] * 10)[0], BRACO_DIR)

    def test_dois_levantados_mas_um_acenando_vale_o_aceno(self):
        mexe = lambda k: 0.05 if k % 2 else -0.05
        esq = [make_lm(p15=(0.66 + mexe(k), 0.10), p16=(0.34, 0.10)) for k in range(10)]
        dir_ = [make_lm(p15=(0.66, 0.10), p16=(0.34 + mexe(k), 0.10)) for k in range(10)]
        self.assertEqual(classify_rules(esq)[0], OI_ESQ)
        self.assertEqual(classify_rules(dir_)[0], OI)

    def test_dois_levantados_um_com_aceno_fraco_e_neutro_nao_danca(self):
        # direita mexe 0.25*s (nem parada nem aceno): sobra só a esquerda levantada
        mexe = lambda k: 0.025 if k % 2 else -0.025
        janela = [make_lm(p15=(0.66, 0.10), p16=(0.34 + mexe(k), 0.10)) for k in range(10)]
        self.assertEqual(classify_rules(janela)[0], BRACO_ESQ)

    def test_pulso_pouco_visivel_e_ignorado(self):
        self.assertEqual(classify_rules([make_lm(p15=(0.66, 0.10, 0.4))])[0], NEUTRO)
        self.assertEqual(classify_rules([make_lm(p15=(0.66, 0.10, 0.5))])[0], BRACO_ESQ)

    def test_oi_pulso_acima_do_cotovelo_oscilando(self):
        self.assertEqual(classify_rules(acenando("p16", y=0.35)), (OI, 90))
        self.assertEqual(classify_rules(acenando("p15", y=0.35, x0=0.66)), (OI_ESQ, 90))

    def test_oi_com_lado(self):
        # mão direita da pessoa (p16) -> oi; esquerda (p15) -> oi_esq; as duas -> oi
        direita = [make_lm(p16=(0.34 + (0.05 if k % 2 else -0.05), 0.35)) for k in range(10)]
        esquerda = [make_lm(p15=(0.66 + (0.05 if k % 2 else -0.05), 0.35)) for k in range(10)]
        ambas = [make_lm(p16=(0.34 + (0.05 if k % 2 else -0.05), 0.35),
                         p15=(0.66 + (0.05 if k % 2 else -0.05), 0.30)) for k in range(10)]
        self.assertEqual(classify_rules(direita), (OI, 90))
        self.assertEqual(classify_rules(esquerda), (OI_ESQ, 90))
        self.assertEqual(classify_rules(ambas), (OI, 90))

    def test_mao_esquerda_acenando_com_direita_levantada_parada(self):
        # a esquerda acena (acima do cotovelo) e a direita está erguida parada: o aceno vence, com o lado certo
        janela = [make_lm(p15=(0.66 + (0.05 if k % 2 else -0.05), 0.35), p16=(0.34, 0.10)) for k in range(10)]
        self.assertEqual(classify_rules(janela)[0], OI_ESQ)

    def test_oi_tem_prioridade_sobre_braco(self):
        self.assertEqual(classify_rules(acenando("p16", y=0.10))[0], OI)

    def test_mao_acima_do_cotovelo_parada_nao_e_oi(self):
        self.assertEqual(classify_rules([make_lm(p16=(0.34, 0.35))] * 10)[0], NEUTRO)
        self.assertEqual(classify_rules([make_lm(p16=(0.34, 0.10))] * 10)[0], BRACO_DIR)

    def test_oscilacao_pequena_nao_e_oi(self):
        # pico-a-pico 0.02 < 0.35*S = 0.07
        self.assertEqual(classify_rules(acenando("p16", y=0.35, amp=0.01))[0], NEUTRO)

    def test_oscilacao_abaixo_do_cotovelo_nao_e_oi(self):
        self.assertEqual(classify_rules(acenando("p16", y=0.55))[0], NEUTRO)

    def test_uma_ida_so_nao_e_oi(self):
        janela = [make_lm(p16=(0.30 + 0.01 * k, 0.35)) for k in range(10)]  # amplitude 0.09, sem volta
        self.assertEqual(classify_rules(janela)[0], NEUTRO)

    def test_oi_senoidal(self):
        janela = [make_lm(p16=(0.34 + 0.06 * math.sin(k * 1.2), 0.35)) for k in range(10)]
        self.assertEqual(classify_rules(janela)[0], OI)

    # --- "oi" x braço levantado (pulso 16 = braço direito; ombro em y=0.30, S=0.20) ---

    def test_braco_levantado_com_tremor_e_braco(self):
        # pico-a-pico 0.10*S = 0.02 e 2 trocas de sinal: mão parada, não é aceno
        xs = [0.34, 0.35, 0.36, 0.35, 0.34, 0.35, 0.35, 0.35, 0.35, 0.35]
        janela = [make_lm(p16=(x, 0.10)) for x in xs]
        self.assertEqual(classify_rules(janela), (BRACO_DIR, 90))

    def test_aceno_acima_da_cabeca_e_oi(self):
        # pico-a-pico 0.5*S = 0.10, 9 trocas
        self.assertEqual(classify_rules(acenando("p16", y=0.10, amp=0.05)), (OI, 90))

    def test_aceno_fraco_e_neutro(self):
        # pico-a-pico 0.25*S = 0.05: nem parado (>= 0.20*S) nem aceno (< 0.35*S)
        self.assertEqual(classify_rules(acenando("p16", y=0.10, amp=0.025)), (NEUTRO, 60))
        self.assertEqual(classify_rules(acenando("p15", y=0.10, x0=0.66, amp=0.025)), (NEUTRO, 60))

    def test_so_duas_trocas_nao_e_oi(self):
        # amplitude larga (0.5*S) mas só ida, volta e ida: 2 trocas; mão não está parada -> neutro
        xs = [0.30, 0.33, 0.36, 0.39, 0.36, 0.33, 0.30, 0.33, 0.36, 0.39]
        janela = [make_lm(p16=(x, 0.35)) for x in xs]
        self.assertEqual(classify_rules(janela)[0], NEUTRO)
        janela = [make_lm(p16=(x, 0.10)) for x in xs]
        self.assertEqual(classify_rules(janela)[0], NEUTRO)

    def test_andar_de_lado_com_braco_levantado_continua_braco(self):
        # o corpo todo desloca 0.2 em x; relativo ao meio dos ombros a mão está parada
        janela = []
        for k in range(10):
            d = 0.02 * k
            janela.append(make_lm(p11=(0.60 + d, 0.30), p12=(0.40 + d, 0.30), p16=(0.34 + d, 0.10)))
        self.assertEqual(classify_rules(janela)[0], BRACO_DIR)


if __name__ == "__main__":
    unittest.main()
