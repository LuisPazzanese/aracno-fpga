import unittest

from mimica.camera import parse_v4l2_devices

SAIDA = """\
pispbe (platform:1000880000.pisp_be):
\t/dev/video20
\t/dev/media0

Intel(R) RealSense(TM) 3D Camera R200 (usb-0000:01:00.0-2):
\t/dev/video0
\t/dev/video1
\t/dev/video2
\t/dev/video3
\t/dev/video4
\t/dev/media2

bcm2835-codec-decode (platform:bcm2835-codec):
\t/dev/video10
"""


class TestCamera(unittest.TestCase):
    def test_parse_blocos(self):
        blocos = parse_v4l2_devices(SAIDA)
        self.assertEqual([b[0][:5] for b in blocos], ["pispb", "Intel", "bcm28"])
        self.assertEqual(blocos[1][1], ["/dev/video%d" % i for i in range(5)])  # media2 não entra
        self.assertEqual(blocos[0][1], ["/dev/video20"])


if __name__ == "__main__":
    unittest.main()
