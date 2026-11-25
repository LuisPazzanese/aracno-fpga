"""MLP 38 -> 32 (relu) -> 4 (softmax) em numpy puro; pesos vêm do train.py."""
import numpy as np


class MlpClassifier:
    def __init__(self, W1, b1, W2, b2, mu, sigma, classes):
        self.W1 = np.asarray(W1, dtype=np.float64)
        self.b1 = np.asarray(b1, dtype=np.float64)
        self.W2 = np.asarray(W2, dtype=np.float64)
        self.b2 = np.asarray(b2, dtype=np.float64)
        self.mu = np.asarray(mu, dtype=np.float64)
        self.sigma = np.asarray(sigma, dtype=np.float64)
        self.classes = [str(c) for c in classes]

    @classmethod
    def load(cls, npz_path):
        d = np.load(npz_path, allow_pickle=False)
        return cls(d["W1"], d["b1"], d["W2"], d["b2"], d["mu"], d["sigma"], d["classes"])

    def probabilities(self, f):
        x = (np.asarray(f, dtype=np.float64) - self.mu) / self.sigma
        h = np.maximum(x @ self.W1 + self.b1, 0.0)
        z = h @ self.W2 + self.b2
        e = np.exp(z - z.max())
        return e / e.sum()

    def predict(self, f):
        """f (38,) -> (índice do gesto, conf 0..100). O índice é o de features.GESTURES."""
        p = self.probabilities(f)
        k = int(np.argmax(p))
        return k, int(round(100.0 * float(p[k])))
