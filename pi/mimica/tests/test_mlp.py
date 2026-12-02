import os
import tempfile
import unittest

import numpy as np

from mimica.mlp import MlpClassifier

E1 = np.exp(1.0)
E2 = np.exp(2.0)


def rede_2x2():
    # x = (f - mu)/sigma ; h = relu(x @ I) ; z = h @ I + b2
    return dict(W1=np.eye(2), b1=np.zeros(2), W2=np.eye(2), b2=np.array([0.5, 0.0]),
                mu=np.array([1.0, 0.0]), sigma=np.array([2.0, 1.0]),
                classes=np.array(["a", "b"]))


class TestMlp(unittest.TestCase):
    def test_softmax_calculado_a_mao(self):
        m = MlpClassifier(**rede_2x2())
        # f=(3,2) -> x=(1,2) -> h=(1,2) -> z=(1.5,2)
        p = m.probabilities([3.0, 2.0])
        esperado = np.array([np.exp(1.5), np.exp(2.0)])
        np.testing.assert_allclose(p, esperado / esperado.sum(), rtol=1e-12)
        self.assertAlmostEqual(float(p.sum()), 1.0)
        k, conf = m.predict([3.0, 2.0])
        self.assertEqual(k, 1)
        self.assertEqual(conf, int(round(100 * esperado[1] / esperado.sum())))  # 62

    def test_relu_zera_negativos(self):
        m = MlpClassifier(**rede_2x2())
        # f=(-1,-3) -> x=(-1,-3) -> h=(0,0) -> z=b2=(0.5,0)
        p = m.probabilities([-1.0, -3.0])
        esperado = np.array([np.exp(0.5), 1.0])
        np.testing.assert_allclose(p, esperado / esperado.sum(), rtol=1e-12)
        self.assertEqual(m.predict([-1.0, -3.0])[0], 0)

    def test_softmax_estavel_com_valores_grandes(self):
        m = MlpClassifier(**rede_2x2())
        k, conf = m.predict([1e4, 0.0])
        self.assertEqual((k, conf), (0, 100))

    def test_load_de_npz(self):
        with tempfile.TemporaryDirectory() as d:
            caminho = os.path.join(d, "mlp.npz")
            np.savez(caminho, **rede_2x2())
            m = MlpClassifier.load(caminho)
        self.assertEqual(m.classes, ["a", "b"])
        self.assertEqual(m.predict([3.0, 2.0]), MlpClassifier(**rede_2x2()).predict([3.0, 2.0]))

    def test_dimensoes_do_projeto(self):
        rng = np.random.RandomState(0)
        m = MlpClassifier(rng.randn(38, 32), np.zeros(32), rng.randn(32, 6), np.zeros(6),
                          np.zeros(38), np.ones(38), ["neutro", "braco_esq", "braco_dir", "oi", "oi_esq", "danca"])
        p = m.probabilities(rng.randn(38))
        self.assertEqual(p.shape, (6,))
        self.assertAlmostEqual(float(p.sum()), 1.0)
        k, conf = m.predict(rng.randn(38))
        self.assertTrue(0 <= k < 6 and 0 <= conf <= 100)


if __name__ == "__main__":
    unittest.main()
