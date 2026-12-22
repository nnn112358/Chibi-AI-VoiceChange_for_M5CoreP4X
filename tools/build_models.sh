#!/bin/sh
# 公式の重みから models.bin（chibi-asr + chibi-tts + chibi-yomi）を作る
#   tools/build_models.sh <chibi-asr の重み> <chibi-weights (tts/ と yomi/)> [出力先]
set -eu
[ $# -ge 2 ] || { echo "usage: $0 ASR_WEIGHTS CHIBI_WEIGHTS [models.bin]" >&2; exit 1; }
here=$(cd "$(dirname "$0")/.." && pwd)
out=${3:-$here/models.bin}
tmp=$(mktemp -d)
trap 'rm -r "$tmp"' EXIT
cmake -S "$here/host" -B "$here/host/build" -DCMAKE_BUILD_TYPE=Release > /dev/null
cmake --build "$here/host/build" -j > /dev/null
py="uv run --no-project --with numpy python"
$py "$here/tools/convert_asr.py" --weights "$1" --out "$tmp/asr.bin" --level 0 --levels 12 --no-decoder > "$tmp/asr.log" &
asr=$!
$py "$here/tools/convert_tts.py" --weights "$2" --out "$tmp/tts.bin" --level 0 --quant q4 --yomi-levels 8 --tts-levels 8 --emb-max 7 > "$tmp/tts.log"
wait $asr
"$here/host/build/pack" "$tmp/asr.bin" "$tmp/tts.bin" "$out"
max=$(($(awk -F', *' '$1 == "model" {print $5}' "$here/partitions.csv")))
size=$(stat -c %s "$out")
[ "$size" -le "$max" ] || { echo "models.bin がパーティションを $((size - max)) B 超えている" >&2; exit 1; }
echo "パーティションの残り: $((max - size)) B"
