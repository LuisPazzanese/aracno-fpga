import math
import unittest

from mimica.rules import BRACO_DIR, BRACO_ESQ, NEUTRO, OI, classify_rules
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

    def test_ambos_levantados_vence_o_mais_alto(self):
        self.assertEqual(classify_rules([make_lm(p15=(0.66, 0.10), p16=(0.34, 0.05))])[0], BRACO_DIR)
        self.assertEqual(classify_rules([make_lm(p15=(0.66, 0.05), p16=(0.34, 0.10))])[0], BRACO_ESQ)

    def test_pulso_pouco_visivel_e_ignorado(self):
        self.assertEqual(classify_rules([make_lm(p15=(0.66, 0.10, 0.4))])[0], NEUTRO)
        self.assertEqual(classify_rules([make_lm(p15=(0.66, 0.10, 0.5))])[0], BRACO_ESQ)

    def test_oi_pulso_acima_do_cotovelo_oscilando(self):
        self.assertEqual(classify_rules(acenando("p16", y=0.35)), (OI, 90))
        self.assertEqual(classify_rules(acenando("p15", y=0.35, x0=0.66)), (OI, 90))

    def test_oi_tem_prioridade_sobre_braco(self):
        self.assertEqual(classify_rules(acenando("p16", y=0.10))[0], OI)

    def test_mao_acima_do_cotovelo_parada_nao_e_oi(self):
        self.assertEqual(classify_rules([make_lm(p16=(0.34, 0.35))] * 10)[0], NEUTRO)
        self.assertEqual(classify_rules([make_lm(p16=(0.34, 0.10))] * 10)[0], BRACO_DIR)

    def test_oscilacao_pequena_nao_e_oi(self):
        # pico-a-pico 0.02 < 0.30*S = 0.06
        self.assertEqual(classify_rules(acenando("p16", y=0.35, amp=0.01))[0], NEUTRO)

    def test_oscilacao_abaixo_do_cotovelo_nao_e_oi(self):
        self.assertEqual(classify_rules(acenando("p16", y=0.55))[0], NEUTRO)

    def test_uma_ida_so_nao_e_oi(self):
        janela = [make_lm(p16=(0.30 + 0.01 * k, 0.35)) for k in range(10)]  # amplitude 0.09, sem volta
        self.assertEqual(classify_rules(janela)[0], NEUTRO)

    def test_oi_senoidal(self):
        janela = [make_lm(p16=(0.34 + 0.06 * math.sin(k * 1.2), 0.35)) for k in range(10)]
        self.assertEqual(classify_rules(janela)[0], OI)


if __name__ == "__main__":
    unittest.main()
