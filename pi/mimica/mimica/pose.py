"""Estimador de pose: MediaPipe Pose Landmarker (lite), modo VIDEO."""
import time

import numpy as np

from .features import OMBRO_D, OMBRO_E


def escolher_maior(poses, largura, altura):
    """Índice da pessoa com maior distância entre ombros (11-12) em pixels, ou None se não há pessoa.

    poses: lista de ndarray (33,3) [x, y normalizados, visibility]. Empate: a primeira da lista.
    """
    melhor, melhor_d = None, -1.0
    for i, lm in enumerate(poses):
        d = float(np.hypot((lm[OMBRO_E, 0] - lm[OMBRO_D, 0]) * largura,
                           (lm[OMBRO_E, 1] - lm[OMBRO_D, 1]) * altura))
        if d > melhor_d:
            melhor, melhor_d = i, d
    return melhor


class PoseEstimator:
    def __init__(self, model_path, num_poses=1):
        """num_poses > 1 segue a pessoa maior, mas o detector roda em todo quadro: 8,2 fps com 1 e 4,0 com 2 ou 3 (Pi 4)."""
        # importações preguiçosas: os testes do PC não precisam de mediapipe nem cv2
        import cv2
        import mediapipe as mp
        from mediapipe.tasks import python as mp_python
        from mediapipe.tasks.python import vision

        self._cv2 = cv2
        self._mp = mp
        opcoes = vision.PoseLandmarkerOptions(
            base_options=mp_python.BaseOptions(model_asset_path=model_path),
            running_mode=vision.RunningMode.VIDEO,
            num_poses=num_poses,
            min_pose_detection_confidence=0.5,
        )
        self._landmarker = vision.PoseLandmarker.create_from_options(opcoes)
        self._last_ts = 0

    def detect_todas(self, frame_bgr):
        """Quadro BGR -> lista de ndarray (33,3) [x, y normalizados 0..1, visibility], uma por pessoa."""
        rgb = self._cv2.cvtColor(frame_bgr, self._cv2.COLOR_BGR2RGB)
        img = self._mp.Image(image_format=self._mp.ImageFormat.SRGB, data=rgb)
        # o MediaPipe exige timestamp estritamente crescente
        ts = max(int(time.monotonic() * 1000), self._last_ts + 1)
        self._last_ts = ts
        res = self._landmarker.detect_for_video(img, ts)
        return [np.array([[p.x, p.y, p.visibility] for p in pts], dtype=np.float64)
                for pts in res.pose_landmarks]

    def detect(self, frame_bgr):
        """Quadro BGR -> landmarks (33,3) da pessoa maior, ou None."""
        poses = self.detect_todas(frame_bgr)
        h, w = frame_bgr.shape[:2]
        i = escolher_maior(poses, w, h)
        return None if i is None else poses[i]

    def close(self):
        self._landmarker.close()
