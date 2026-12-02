import unittest

import numpy as np

from mimica import features as F
from synth import make_lm


class TestFrameFeatures(unittest.TestCase):
    def test_normalizacao_exata(self):
        f = F.frame_features(make_lm())
        esperado = [0.5, 0.0, -0.5, 0.0,        # ombros
                    0.75, 0.75, -0.75, 0.75,    # cotovelos
                    0.8, 1.5, -0.8, 1.5,        # pulsos
                    0.35, 1.75, -0.35, 1.75,    # quadris
                    1.0, 1.0]                   # visibilidade dos pulsos
        self.assertEqual(f.shape, (18,))
        np.testing.assert_allclose(f, esperado, atol=1e-12)

    def test_visibilidade_dos_pulsos(self):
        f = F.frame_features(make_lm(p15=(0.66, 0.6, 0.25), p16=(0.34, 0.6, 0.75)))
        self.assertAlmostEqual(f[16], 0.25)
        self.assertAlmostEqual(f[17], 0.75)

    def test_escala_minima(self):
        lm = make_lm(p11=(0.5, 0.3), p12=(0.5, 0.3))
        self.assertAlmostEqual(F.shoulder_scale(lm), 1e-3)
        f = F.frame_features(lm)  # não pode dar inf/nan
        self.assertTrue(np.all(np.isfinite(f)))

    def test_invariante_a_translacao_e_escala(self):
        a = make_lm()
        b = a.copy()
        b[:, :2] = b[:, :2] * 0.5 + 0.1
        np.testing.assert_allclose(F.frame_features(a), F.frame_features(b), atol=1e-9)


class TestWindow(unittest.TestCase):
    def test_forma(self):
        w = F.WindowFeatures(10)
        self.assertEqual(w.push(F.frame_features(make_lm())).shape, (38,))

    def test_repete_primeiro_quadro(self):
        f = F.frame_features(make_lm())
        w = F.WindowFeatures(10)
        r = w.push(f)
        np.testing.assert_allclose(r[:18], f)
        np.testing.assert_allclose(r[18:36], 0.0, atol=1e-12)
        self.assertEqual(list(r[36:]), [0, 0])
        g = f + 1.0
        r = w.push(g)  # 9 cópias do primeiro + g
        np.testing.assert_allclose(r[:18], (9 * f + g) / 10.0)
        np.testing.assert_allclose(r[18:36], np.std([f] * 9 + [g], axis=0))

    def test_janela_desliza(self):
        w = F.WindowFeatures(3)
        f = F.frame_features(make_lm())
        for k in range(10):
            r = w.push(f + k)
        np.testing.assert_allclose(r[:18], f + 8.0)  # média dos quadros 7,8,9

    def test_trocas_de_sinal_dos_pulsos(self):
        w = F.WindowFeatures(10)
        base = F.frame_features(make_lm())
        for k in range(10):
            f = base.copy()
            f[8] += 0.1 * (k % 2)    # x do pulso E vai e volta
            f[10] += 0.01 * k        # x do pulso D só cresce
            r = w.push(f)
        self.assertEqual(r[36], 8)   # 10 quadros zigue-zague: 9 diferenças, 8 trocas
        self.assertEqual(r[37], 0)

    def test_sign_changes_ignora_zero(self):
        self.assertEqual(F.sign_changes([0, 1, 1, 0, 0, 1, 2]), 2)  # + 0 - 0 + +
        self.assertEqual(F.sign_changes([0, 1, 1, 2, 2, 3]), 0)  # + 0 + 0 +
        self.assertEqual(F.sign_changes([0, 0, 0]), 0)
        self.assertEqual(F.sign_changes([0, 1]), 0)

    def test_reset(self):
        w = F.WindowFeatures(4)
        f = F.frame_features(make_lm())
        w.push(f + 5)
        w.reset()
        np.testing.assert_allclose(w.push(f)[:18], f)


class TestMirror(unittest.TestCase):
    def test_troca_pares_e_espelha_x(self):
        lm = make_lm()
        m = F.mirror(lm)
        for a, b in [(11, 12), (13, 14), (15, 16), (23, 24)]:
            self.assertAlmostEqual(m[a, 0], 1.0 - lm[b, 0])
            self.assertAlmostEqual(m[a, 1], lm[b, 1])
            self.assertAlmostEqual(m[b, 0], 1.0 - lm[a, 0])
        self.assertAlmostEqual(m[0, 0], 1.0 - lm[0, 0])
        self.assertIsNot(m, lm)

    def test_involucao(self):
        lm = make_lm(p15=(0.7, 0.1, 0.4))
        np.testing.assert_allclose(F.mirror(F.mirror(lm)), lm, atol=1e-12)

    def test_visibilidade_acompanha_o_ponto(self):
        m = F.mirror(make_lm(p15=(0.7, 0.1, 0.4)))
        self.assertAlmostEqual(m[16, 2], 0.4)

    def test_rotulos(self):
        self.assertEqual(F.mirror_label("braco_esq"), "braco_dir")
        self.assertEqual(F.mirror_label("braco_dir"), "braco_esq")
        self.assertEqual(F.mirror_label("oi"), "oi_esq")
        self.assertEqual(F.mirror_label("oi_esq"), "oi")
        self.assertEqual(F.mirror_label("neutro"), "neutro")
        self.assertEqual(F.mirror_label("danca"), "danca")

    def test_gestos(self):
        self.assertEqual(F.GESTURES, ["neutro", "braco_esq", "braco_dir", "oi", "oi_esq", "danca"])


if __name__ == "__main__":
    unittest.main()
