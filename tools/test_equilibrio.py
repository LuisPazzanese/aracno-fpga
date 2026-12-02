#!/usr/bin/env python3
"""Testes de tools/equilibrio.py. Rodar: cd tools && python3 -m unittest   (ou python3 -m unittest discover -s tools)."""
import json
import math
import unittest
from pathlib import Path

import numpy as np

import equilibrio as eq


class Margem(unittest.TestCase):
    def quadrado(self, lado=200.0, z=-100.0):
        h = lado / 2
        return np.array([[h, h, z], [h, -h, z], [-h, -h, z], [-h, h, z]])

    def test_com_no_centro_margem_e_metade_do_lado(self):
        m, _, _ = eq.margem_apoio(self.quadrado(200.0), np.array([0.0, 0.0, 50.0]))
        self.assertAlmostEqual(m, 100.0, places=6)

    def test_com_fora_da_negativa(self):
        m, aresta, _ = eq.margem_apoio(self.quadrado(200.0), np.array([150.0, 0.0, 50.0]))
        self.assertAlmostEqual(m, -50.0, places=6)
        self.assertIsNotNone(aresta)

    def test_aresta_mais_proxima(self):
        m, _, _ = eq.margem_apoio(self.quadrado(200.0), np.array([60.0, 10.0, 0.0]))
        self.assertAlmostEqual(m, 40.0, places=6)

    def test_plano_inclinado_recuperado(self):
        a, b, c = 0.10, -0.05, -120.0
        xy = [(-90, -60), (90, -60), (90, 70), (-90, 70), (0, 0), (30, -20)]
        pts = np.array([[x, y, a * x + b * y + c] for x, y in xy])
        got = eq.ajusta_plano(pts)
        for esperado, obtido in zip((a, b, c), got):
            self.assertAlmostEqual(esperado, obtido, places=9)

    def test_projecao_ao_longo_da_normal_no_plano_inclinado(self):
        # quadrado de lado 200 no plano inclinado; CoM 80 mm acima do centro SEGUNDO A NORMAL -> margem 100 exata.
        a, b, c = 0.2, 0.1, -100.0
        n = np.array([-a, -b, 1.0])
        n /= np.linalg.norm(n)
        _, e1, e2 = eq._base_plano((a, b, c))
        centro = np.array([0.0, 0.0, c])
        pes = np.array([centro + 100 * (sx * e1 + sy * e2) for sx, sy in ((1, 1), (1, -1), (-1, -1), (-1, 1))])
        m, _, plano = eq.margem_apoio(pes, centro + 80.0 * n)
        self.assertAlmostEqual(m, 100.0, places=6)
        for esperado, obtido in zip((a, b, c), plano):
            self.assertAlmostEqual(esperado, obtido, places=9)
        # projetar na vertical (errado) daria 100 - 80*sen(inclinação) em alguma aresta: o resultado acima não pode ser esse
        com_vert = np.array([0.0, 0.0, c + 80.0])
        m_vert, _, _ = eq.margem_apoio(pes, com_vert)
        self.assertGreater(abs(m_vert - 100.0), 5.0)

    def test_pes_colineares_nao_tem_poligono(self):
        pes = np.array([[0.0, 0.0, -100.0], [50.0, 0.0, -100.0], [100.0, 0.0, -100.0]])
        m, aresta, _ = eq.margem_apoio(pes, np.array([50.0, 0.0, 0.0]))
        self.assertEqual(m, -math.inf)
        self.assertIsNone(aresta)


class Geometria(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.g = eq.carrega_geometria()

    def folhas(self, obj, caminho=""):
        if isinstance(obj, dict):
            if "valor" in obj:
                yield caminho, obj
            else:
                for k, v in obj.items():
                    if not k.startswith("_"):
                        yield from self.folhas(v, caminho + "/" + k)

    def test_todo_valor_declara_se_e_inferencia(self):
        with open(eq.GEOMETRIA_PADRAO, encoding="utf-8") as f:
            bruto = json.load(f)
        n = 0
        for caminho, folha in self.folhas(bruto):
            n += 1
            self.assertIsInstance(folha.get("_inferencia"), bool, caminho)
        self.assertGreater(n, 30)

    def test_alturas_medidas_reproduzidas_pelo_modelo(self):
        g = self.g
        em_pe, deit = g["medido"]["em_pe"], g["medido"]["deitada"]
        pe = eq.angulos_pose(*eq.EM_PE)
        de = eq.angulos_pose(*eq.DEITADA)
        _, _, s2_pe, p_pe = eq.fk_perna(g, 1, pe[3], pe[4], pe[5])
        _, _, s2_de, _ = eq.fk_perna(g, 1, de[3], de[4], de[5])
        self.assertAlmostEqual(-p_pe[2], em_pe["acrilico_mm"], delta=0.5)
        self.assertAlmostEqual(em_pe["acrilico_mm"] + s2_pe[2], em_pe["joelho_mm"], delta=0.5)
        self.assertAlmostEqual(deit["acrilico_mm"] + s2_de[2], deit["joelho_mm"], delta=0.5)

    def test_em_pe_seis_pes_na_mesma_altura_e_simetricos(self):
        pes = eq.pes_do_corpo(self.g, eq.angulos_pose(*eq.EM_PE))
        self.assertTrue(np.allclose(pes[:, 2], pes[0, 2], atol=1e-9))
        for d, e in ((0, 3), (1, 4), (2, 5)):          # R x L espelhados em y
            self.assertAlmostEqual(pes[d][0], pes[e][0], places=9)
            self.assertAlmostEqual(pes[d][1], -pes[e][1], places=9)

    def test_joelho_60_ergue_o_pe_e_sai_do_chao(self):
        g = self.g
        ang = eq.angulos_pose(*eq.EM_PE)
        ang[1 * 3 + 1] = 60
        pes = eq.pes_do_corpo(g, ang)
        self.assertGreater(pes[1][2] - pes[0][2], 10.0)
        chao, _ = eq.escolhe_chao(g, pes, ang)
        self.assertEqual(chao, [0, 2, 3, 4, 5])

    def test_pe_mais_de_5mm_acima_do_plano_sai_mesmo_com_joelho_igual_ao_tornozelo(self):
        g = self.g
        ang = eq.angulos_pose(*eq.EM_PE)
        pes = eq.pes_do_corpo(g, ang)
        pes[4][2] += 8.0     # perna LM 8 mm mais alta (sem mexer nos ângulos)
        chao, _ = eq.escolhe_chao(g, pes, ang)
        self.assertNotIn(4, chao)
        self.assertEqual(len(chao), 5)

    def test_deitada_apoia_na_barriga(self):
        r = eq.analisa_pose(self.g, eq.angulos_pose(*eq.DEITADA))
        self.assertEqual(r["modo"], "barriga")
        self.assertGreater(r["margem_mm"], 0)


class Movimento(unittest.TestCase):
    def test_passos_acumulam_e_margem_responde_a_carga(self):
        g = eq.carrega_geometria()
        tabela = {("M_X", 1): [{"pause_ms": 0, "set": [[1, 60]]}, {"pause_ms": 0, "set": [[4, 60]]}]}
        inicio, linhas = eq.roda_motion(g, tabela, "M_X", 1, antes=[])
        self.assertEqual([l["passo"] for l in linhas], [0, 1, 2])
        self.assertEqual(linhas[1]["no_chao"], ["RM", "RB", "LF", "LM", "LB"])
        self.assertEqual(linhas[2]["no_chao"], ["RB", "LF", "LM", "LB"])
        # carga empurrada para fora do lado dos pés no chão encolhe a margem do passo 2
        _, longe = eq.roda_motion(g, tabela, "M_X", 1, antes=[], powerbank_dy=-3000.0)
        self.assertLess(longe[2]["margem_mm"], linhas[2]["margem_mm"] - 100.0)


if __name__ == "__main__":
    unittest.main()
