# Chibi-AI-VoiceChange for M5Stack CoreP4X (ESP32-P4)
# Author: @nnn112358 (https://github.com/nnn112358)
# SPDX-License-Identifier: Apache-2.0
"""合成した音声を、mic_test.py で使う 16 kHz モノラル 16 ビットの WAV にする（*_wav.py の共通部分）"""
import math
import wave
from pathlib import Path

import numpy as np
from scipy.signal import resample_poly

RATE = 16000


def save_clip(path: Path, x, rate: int, text: str = ""):
    """ピークを最大値の 90% にそろえて書く"""
    g = math.gcd(int(rate), RATE)
    x = resample_poly(np.asarray(x, dtype=np.float64), RATE // g, int(rate) // g)
    x *= 0.9 * 32767 / max(1e-9, np.abs(x).max())
    path.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(path), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(x.astype("<i2").tobytes())
    print(f"{path.name} {len(x) / RATE:.1f}s {text}")
