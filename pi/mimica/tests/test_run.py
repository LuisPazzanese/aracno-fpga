import os
import sys
import unittest
from collections import deque

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import run  # noqa: E402


class TestSuavizar(unittest.TestCase):
    def test_maioria_das_ultimas_3(self):
        self.assertEqual(run.VOTOS, 3)
        h = deque(maxlen=run.VOTOS)
        for _ in range(5):
            h.append((0, 60))
        h.append((3, 90))
        self.assertEqual(run.suavizar(h), (0, 60))   # 0, 0, 3 -> neutro
        h.append((3, 90))
        self.assertEqual(run.suavizar(h), (3, 90))   # 0, 3, 3 -> oi (com 5 votos ainda seria neutro)


if __name__ == "__main__":
    unittest.main()
