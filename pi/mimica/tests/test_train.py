"""Treino de ponta a ponta com CSV sintéticos; confere que o mlp.npz exportado reproduz o treino."""
import math
import os
import tempfile
import unittest

import numpy as np

from mimica.features import GESTURES
from mimica.mlp import MlpClassifier
from synth import make_lm

try:
    import sklearn  # noqa: F401
    import train
    TEM_SKLEARN = True
except ImportError:
    TEM_SKLEARN = False


def gerar_csv(caminho, rotulo, seed, n=160):
    rng = np.random.RandomState(seed)
    fase = rng.uniform(0, 6)
    linhas = []
    for k in range(n):
        j = rng.normal(0, 0.004, 2)
        if rotulo == "neutro":
            lm = make_lm()
        elif rotulo == "braco_esq":
            lm = make_lm(p15=(0.66, 0.08), p13=(0.65, 0.2))
        elif rotulo == "braco_dir":
            lm = make_lm(p16=(0.34, 0.08), p14=(0.35, 0.2))
        elif rotulo == "oi":
            lm = make_lm(p16=(0.34 + 0.06 * math.sin(1.3 * k + fase), 0.35))
        elif rotulo == "danca":
            lm = make_lm(p15=(0.66, 0.08), p13=(0.65, 0.2), p16=(0.34, 0.08), p14=(0.35, 0.2))
        else:
            lm = make_lm(p15=(0.66 + 0.06 * math.sin(1.3 * k + fase), 0.35))
        lm[:, :2] += j
        linhas.append("%d,%s" % (k * 50, ",".join("%.6f" % v for v in lm.reshape(-1))))
    cab = "ts_ms," + ",".join("x%d,y%d,v%d" % (i, i, i) for i in range(33))
    with open(caminho, "w") as f:
        f.write(cab + "\n" + "\n".join(linhas) + "\n")


@unittest.skipUnless(TEM_SKLEARN, "scikit-learn não instalado")
class TestTrain(unittest.TestCase):
    def test_parse_nome(self):
        self.assertEqual(train.parse_nome("data/s1_luiz_braco_esq.csv"), ("s1", "luiz", "braco_esq"))
        self.assertEqual(train.parse_nome("s2_ana_oi.csv"), ("s2", "ana", "oi"))

    def test_treino_exporta_modelo_equivalente(self):
        with tempfile.TemporaryDirectory() as d:
            for sessao, seed in (("s1", 10), ("s2", 20)):
                for i, g in enumerate(GESTURES):
                    gerar_csv(os.path.join(d, "%s_ana_%s.csv" % (sessao, g)), g, seed + i)
            Xtr, ytr = train.montar(d, {"s1"}, 10)
            Xte, yte = train.montar(d, {"s2"}, 10)
            self.assertEqual(Xtr.shape[1], 38)
            self.assertEqual(len(ytr), 2 * len(GESTURES) * 160)  # arquivo + espelho
            out = os.path.join(d, "model", "mlp.npz")
            acc, recall, conf = train.treinar(Xtr, ytr, Xte, yte, out)
            self.assertGreaterEqual(acc, 0.9)
            self.assertEqual(int(conf.sum()), len(yte))
            mlp = MlpClassifier.load(out)
            self.assertEqual(mlp.classes, GESTURES)
            pred = np.array([mlp.predict(x)[0] for x in Xte])
            self.assertAlmostEqual(float((pred == yte).mean()), acc)


if __name__ == "__main__":
    unittest.main()
