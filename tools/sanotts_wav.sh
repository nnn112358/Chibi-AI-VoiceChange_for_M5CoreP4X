#!/bin/sh
# sanoTTS-jp で文を合成し、mic_test.py で使う 16 kHz モノラルの WAV を作る
#   tools/sanotts_wav.sh <sanoTTS-jp> <piper-plus> <saanotts-jp-v4-stage4.pt> <出力フォルダ> "文1" "文2" ...
# 出力は 1.wav, 2.wav ...。漢字の読みに piper-plus の G2P（OpenJTalk）を使う。どちらのリポジトリにも書き込まない。
# モデルは「つくよみちゃんコーパス」(CV.夢前黎) を素材に含む。利用条件は sanoTTS-jp の LICENSE-MODEL.md
set -eu
[ $# -ge 5 ] || { echo "usage: $0 SANOTTS_JP PIPER_PLUS CKPT.pt OUTDIR TEXT..." >&2; exit 1; }
repo=$1 ckpt=$3 out=$4
export PIPER_PLUS_ROOT="$2" PYTHONDONTWRITEBYTECODE=1 PYTHONPATH="$1/src"
shift 4
tmp=$(mktemp -d)
trap 'rm -r "$tmp"' EXIT
mkdir -p "$out"
i=0
for text in "$@"; do
    i=$((i + 1))
    uv run --no-project --python 3.12 --extra-index-url https://download.pytorch.org/whl/cpu --with 'torch==2.6.0+cpu' \
        --with numpy --with soundfile --with pyopenjtalk-plus python "$repo/scripts/synthesize_student.py" \
        --ckpt "$ckpt" --device cpu --text "$text" --out "$tmp/$i" > "$tmp/log" 2>&1 || { cat "$tmp/log" >&2; exit 1; }
    [ -f "$tmp/$i/cli_000.wav" ] || { cat "$tmp/log" >&2; exit 1; }
    ffmpeg -v error -y -i "$tmp/$i/cli_000.wav" -ar 16000 -ac 1 -c:a pcm_s16le "$out/$i.wav"
done
