# Chibi-AI-VoiceChange for M5Stack CoreP4X (ESP32-P4)
# Author: @nnn112358 (https://github.com/nnn112358)
# SPDX-License-Identifier: Apache-2.0
"""Style-Bert-VITS2 (JP-Extra) で文を合成し、mic_test.py で使う 16 kHz モノラルの WAV を作る。

  PYTHONPATH=<Style-Bert-VITS2 のリポジトリ> uv run --no-project --python 3.11 --extra-index-url https://download.pytorch.org/whl/cpu --with 'torch==2.6.0+cpu' --with 'transformers<4.50' \\
      --with safetensors --with onnxruntime --with accelerate --with pyopenjtalk-dict --with loguru --with 'pydantic>=2' --with num2words --with scipy \\
      --with 'numpy<2' --with numba --with pyworld-prebuilt --with jaconv --with cmudict --with sentencepiece --with protobuf \\
      python tools/sbv2_wav.py --model <モデルのフォルダ> --bert <deberta-v2-large-japanese-char-wwm> --out DIR "文1" "文2"
出力は DIR/1.wav, DIR/2.wav ...。モデルのフォルダには *.safetensors と config.json と style_vectors.npy を置く。
"""
import argparse
from pathlib import Path

from style_bert_vits2.constants import Languages
from style_bert_vits2.nlp import bert_models
from style_bert_vits2.tts_model import TTSModel

from clip import save_clip

ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
ap.add_argument("--model", type=Path, required=True)
ap.add_argument("--bert", required=True)
ap.add_argument("--out", type=Path, required=True)
ap.add_argument("--length", type=float, default=1.0, help="大きいほどゆっくり")
ap.add_argument("texts", nargs="+")
a = ap.parse_args()

bert_models.load_model(Languages.JP, a.bert)
bert_models.load_tokenizer(Languages.JP, a.bert)
model = TTSModel(next(a.model.glob("*.safetensors")), a.model / "config.json", a.model / "style_vectors.npy", "cpu")
for i, text in enumerate(a.texts, 1):
    rate, pcm = model.infer(text, language=Languages.JP, length=a.length)
    save_clip(a.out / f"{i}.wav", pcm, rate, text)
