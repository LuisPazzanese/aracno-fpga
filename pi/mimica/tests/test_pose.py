import unittest

from mimica.pose import escolher_maior
from synth import make_lm


def pessoa(ombro_e_x, ombro_d_x, y=0.30):
    return make_lm(p11=(ombro_e_x, y), p12=(ombro_d_x, y))


class TestEscolherMaior(unittest.TestCase):
    def test_sem_pessoa(self):
        self.assertIsNone(escolher_maior([], 640, 480))

    def test_escolhe_a_de_ombros_mais_largos(self):
        pequena, grande = pessoa(0.30, 0.20), pessoa(0.80, 0.55)
        self.assertEqual(escolher_maior([pequena, grande], 640, 480), 1)
        self.assertEqual(escolher_maior([grande, pequena], 640, 480), 0)

    def test_troca_quando_a_outra_cresce(self):
        a = pessoa(0.40, 0.25)            # 0.15
        b = pessoa(0.80, 0.70)            # 0.10
        self.assertEqual(escolher_maior([a, b], 640, 480), 0)
        b = pessoa(0.90, 0.70)            # 0.20: agora b é maior
        self.assertEqual(escolher_maior([a, b], 640, 480), 1)

    def test_distancia_em_pixels_nao_normalizada(self):
        # horizontal 0.10 * 640 = 64 px; vertical 0.12 * 480 = 57.6 px (maior em coordenadas normalizadas)
        h = make_lm(p11=(0.50, 0.30), p12=(0.40, 0.30))
        v = make_lm(p11=(0.50, 0.30), p12=(0.50, 0.42))
        self.assertEqual(escolher_maior([h, v], 640, 480), 0)


if __name__ == "__main__":
    unittest.main()
