import unittest

from mimica import protocol as P


class TestProtocol(unittest.TestCase):
    def test_bytes_literais(self):
        b = P.pack_gesture(1, 3, 90, 1)
        self.assertEqual(b, bytes([0x41, 0x4A, 0x47, 0x31, 0x01, 0x00, 0x00, 0x00, 0x03, 0x5A, 0x01, 0x00]))

    def test_gestos_0_a_5(self):
        for g in range(6):
            self.assertEqual(P.pack_gesture(1, g, 90, 1)[8], g)

    def test_tamanho_e_magic(self):
        b = P.pack_gesture(7, 0, 60, 0)
        self.assertEqual(len(b), 12)
        self.assertEqual(b[:4], b"AJG1")
        self.assertEqual(b[11], 0)  # reservado

    def test_little_endian(self):
        b = P.pack_gesture(0x01020304, 2, 0, 0)
        self.assertEqual(b[4:8], bytes([0x04, 0x03, 0x02, 0x01]))

    def test_seq_u32_envolve(self):
        self.assertEqual(P.pack_gesture(0x1_0000_0002, 0, 0, 0)[4:8], bytes([2, 0, 0, 0]))

    def test_status_roundtrip(self):
        raw = b"AJS1" + (0x01020304).to_bytes(4, "little") + bytes([2, 3, 1, 0])
        self.assertEqual(P.unpack_status(raw), (0x01020304, 2, 3, 1))

    def test_status_invalido(self):
        ok = b"AJS1" + bytes(8)
        P.unpack_status(ok)
        with self.assertRaises(ValueError):
            P.unpack_status(b"AJG1" + bytes(8))   # magic de gesto não é status
        with self.assertRaises(ValueError):
            P.unpack_status(ok[:11])
        with self.assertRaises(ValueError):
            P.unpack_status(ok + b"\x00")


class TestStatusTexto(unittest.TestCase):
    def test_poses_de_standby(self):
        for pose, nome in ((3, "dormindo"), (4, "acordando"), (5, "deitando")):
            self.assertEqual(P.status_texto((1, pose, 0, 1), 0.2), nome + " M_NONE")

    def test_pose_e_motion(self):
        self.assertEqual(P.status_texto((1, 1, 18, 1), 0.0), "pata_esq_no_ar M_WAVE")

    def test_codigo_desconhecido(self):
        self.assertEqual(P.status_texto((1, 9, 99, 1), 0.0), "?9 ?99")

    def test_status_velho_ou_ausente(self):
        self.assertEqual(P.status_texto((1, 0, 1, 1), 1.6), "--")
        self.assertEqual(P.status_texto((1, 0, 1, 1), 1.4), "em_pe M_STAND")
        self.assertEqual(P.status_texto(None, None), "--")
        self.assertEqual(P.status_texto((1, 0, 1, 1), None), "--")


if __name__ == "__main__":
    unittest.main()
