"""Estimador de pose: MediaPipe Pose Landmarker (lite), modo VIDEO."""
import time

import numpy as np


class PoseEstimator:
    def __init__(self, model_path):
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
            num_poses=1,
            min_pose_detection_confidence=0.5,
        )
        self._landmarker = vision.PoseLandmarker.create_from_options(opcoes)
        self._last_ts = 0

    def detect(self, frame_bgr):
        """Quadro BGR -> ndarray (33,3) [x, y normalizados 0..1, visibility] ou None."""
        rgb = self._cv2.cvtColor(frame_bgr, self._cv2.COLOR_BGR2RGB)
        img = self._mp.Image(image_format=self._mp.ImageFormat.SRGB, data=rgb)
        # o MediaPipe exige timestamp estritamente crescente
        ts = max(int(time.monotonic() * 1000), self._last_ts + 1)
        self._last_ts = ts
        res = self._landmarker.detect_for_video(img, ts)
        if not res.pose_landmarks:
            return None
        pts = res.pose_landmarks[0]
        return np.array([[p.x, p.y, p.visibility] for p in pts], dtype=np.float64)

    def close(self):
        self._landmarker.close()
