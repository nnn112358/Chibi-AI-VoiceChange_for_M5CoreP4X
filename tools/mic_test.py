# Chibi-AI-VoiceChange for M5Stack CoreP4X (ESP32-P4)
# Author: @nnn112358 (https://github.com/nnn112358)
# SPDX-License-Identifier: Apache-2.0
"""PC のスピーカーから WAV を流し、CoreP4X のマイクで 7 秒録音して、文字起こしと読み上げを試す。

同じ WAV を LAN で直接送ったときの文字起こしと比べ、空気を通したことによる違いを見る。
  uv run --no-project python tools/mic_test.py --url http://<IP> [--save DIR] a.wav b.wav
WAV は 16 kHz モノラル。声の大きさは合成器ごとに違うので、ピークをそろえてから流す。6.5 秒を超えた分は使わない。
"""
import argparse
import io
import subprocess
import time
import wave
from array import array
from pathlib import Path

from net_cmd import Device


def head(path: str, seconds: float = 6.5) -> bytes:
    with wave.open(path) as w:
        rate, pcm = w.getframerate(), w.readframes(int(w.getframerate() * seconds))
    x = array("h", pcm)
    gain = 0.9 * 32767 / max(1, max(map(abs, x), default=1))
    pcm = array("h", (int(v * gain) for v in x)).tobytes()
    out = io.BytesIO()
    with wave.open(out, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(pcm)
    return out.getvalue()


def level(wav: bytes) -> tuple[int, float]:
    with wave.open(io.BytesIO(wav)) as w:
        x = memoryview(w.readframes(w.getnframes())).cast("h")
    return max(map(abs, x), default=0), (sum(v * v for v in x) / max(1, len(x))) ** 0.5


def distance(a: str, b: str) -> int:
    row = list(range(len(b) + 1))
    for i, x in enumerate(a, 1):
        prev, row[0] = row[0], i
        for j, y in enumerate(b, 1):
            prev, row[j] = row[j], min(row[j] + 1, row[j - 1] + 1, prev + (x != y))
    return row[-1]


def record_while_playing(dev: Device, wav: bytes, volume: int) -> dict:
    """録音が始まってから流し、読み上げまで終わったときの結果を返す"""
    dev.json("/start", b"")  # 録音を始めてから応答する
    time.sleep(0.3)  # 始まった直後の音は録れないことがある
    subprocess.run(["paplay", f"--volume={65536 * volume // 100}", "/dev/stdin"], input=wav, check=True)
    while (s := dev.json("/status"))["phase"] != "idle":
        time.sleep(0.2)
    return s["turn"]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--url", required=True)
    ap.add_argument("--save", type=Path, help="録音と合成音声の保存先")
    ap.add_argument("--volume", type=int, default=100, help="PC での再生音量 (%%)。PC の音量設定に掛かる")
    ap.add_argument("wavs", nargs="+")
    a = ap.parse_args()
    dev = Device(a.url)
    errors = chars = 0
    for path in a.wavs:
        wav = head(path)
        direct = dev.json("/asr", wav)["turn"]["text"]
        t = record_while_playing(dev, wav, a.volume)
        rec = dev.call("/rec.wav")
        peak, rms = level(rec)
        d = distance(t["text"], direct)
        errors += d
        chars += len(direct)
        print(f"{Path(path).name}: 録音 {t['rec_s']}s ピーク {peak} RMS {rms:.0f} / 認識 {t['asr_ms']} ms ({t['asr_s']}s 分) / 声まで {t['wait_ms']} ms / 違い {d}/{len(direct)} 文字")
        print(f"  LAN   : {direct}\n  マイク: {t['text'] or t['error']}\n  読み  : {t['reading']}", flush=True)
        if a.save:
            a.save.mkdir(parents=True, exist_ok=True)
            (a.save / f"{Path(path).stem}_rec.wav").write_bytes(rec)
            (a.save / f"{Path(path).stem}_tts.wav").write_bytes(dev.call("/tts.wav"))
    print(f"LAN で送った場合との違い: {errors}/{chars} 文字 ({100 * errors / max(1, chars):.1f}%)")


if __name__ == "__main__":
    main()
