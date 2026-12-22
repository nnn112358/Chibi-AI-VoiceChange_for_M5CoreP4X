#!/bin/sh
# piper-plus で文を合成し、mic_test.py で使う 16 kHz モノラルの WAV を作る
#   tools/piper_wav.sh <model.onnx> <config.json> <出力.wav> "文"
# 話す速さは環境変数 LENGTH_SCALE（大きいほどゆっくり。つくよみちゃんのモデルの推奨は 1.5）
set -eu
[ $# -eq 4 ] || { echo "usage: $0 MODEL.onnx CONFIG.json OUT.wav TEXT" >&2; exit 1; }
tmp=$(mktemp -d)
trap 'rm -r "$tmp"' EXIT
${PIPER_PLUS:-uvx --python 3.12 --from piper-plus==2.0.0 piper-plus} -m "$1" -c "$2" --length-scale "${LENGTH_SCALE:-1.5}" -f "$tmp/a.wav" "$4"
ffmpeg -v error -y -i "$tmp/a.wav" -ar 16000 -ac 1 -c:a pcm_s16le "$3"
