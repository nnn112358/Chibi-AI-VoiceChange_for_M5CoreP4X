# Chibi-AI-VoiceChange for M5Stack CoreP4X (ESP32-P4)
# Author: @nnn112358 (https://github.com/nnn112358)
# SPDX-License-Identifier: Apache-2.0
"""Qwen3-TTS (CustomVoice) で文を合成し、mic_test.py で使う 16 kHz モノラルの WAV を作る（GPU を使う）。

  uv run --no-project --python <qwen-tts を入れた venv> python tools/qwen3tts_wav.py --out DIR "文1" "文2"
モデルを PC に保存してあれば、--model にそのフォルダを渡せる。
出力は DIR/1.wav, DIR/2.wav ...。日本語が母語の話者は Ono_Anna（女声）。
"""
import argparse
from pathlib import Path

import torch
from qwen_tts import Qwen3TTSModel

from clip import save_clip

ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
ap.add_argument("--model", default="Qwen/Qwen3-TTS-12Hz-1.7B-CustomVoice")
ap.add_argument("--speaker", default="Ono_Anna")
ap.add_argument("--out", type=Path, required=True)
ap.add_argument("--seed", type=int, default=0)
ap.add_argument("texts", nargs="+")
a = ap.parse_args()

torch.manual_seed(a.seed)
model = Qwen3TTSModel.from_pretrained(a.model, device_map="cuda:0", dtype=torch.bfloat16)
n = len(a.texts)
wavs, rate = model.generate_custom_voice(text=a.texts, language=["Japanese"] * n, speaker=[a.speaker] * n)
for i, (text, x) in enumerate(zip(a.texts, wavs), 1):
    save_clip(a.out / f"{i}.wav", x, rate, text)
