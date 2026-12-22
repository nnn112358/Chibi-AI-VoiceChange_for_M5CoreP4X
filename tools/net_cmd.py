# Chibi-AI-VoiceChange for M5Stack CoreP4X (ESP32-P4)
# Author: @nnn112358 (https://github.com/nnn112358)
# SPDX-License-Identifier: Apache-2.0
"""LAN (HTTP) から CoreP4X を操作・確認する。URL は --url か環境変数 CHIBI_AI_VOICECHANGE_URL（画面の下に出る）。

  uv run --no-project python tools/net_cmd.py status              # 状態・直近の結果・メモリ
  uv run --no-project python tools/net_cmd.py log
  uv run --no-project python tools/net_cmd.py say "こんにちは。"  # 読み上げ（--quiet で鳴らさない）
  uv run --no-project python tools/net_cmd.py read "今日は雨。"   # 読みとアクセントだけ
  uv run --no-project python tools/net_cmd.py asr a.wav b.wav     # 文字起こしだけ
  uv run --no-project python tools/net_cmd.py talk a.wav          # 文字起こしして読み上げ
  uv run --no-project python tools/net_cmd.py record              # 7 秒録音して読み上げ
  uv run --no-project python tools/net_cmd.py save rec.wav tts.wav   # 直近の録音と合成音声
  uv run --no-project python tools/net_cmd.py set --voice yamato --volume 200
  uv run --no-project python tools/net_cmd.py verify a.wav ...    # PC 版（host/build/asr_host）と結果を比べる
"""
import argparse
import json
import os
import subprocess
import sys
import urllib.error
import urllib.request
from pathlib import Path

HERE = Path(__file__).resolve().parent


class Device:
    def __init__(self, url: str):
        self.url = url.rstrip("/")

    def call(self, path: str, body: bytes | None = None, timeout: float = 120) -> bytes:
        req = urllib.request.Request(self.url + path, data=body)
        try:
            with urllib.request.urlopen(req, timeout=timeout) as r:
                return r.read()
        except urllib.error.HTTPError as e:
            raise SystemExit(f"{path}: HTTP {e.code} {e.read().decode(errors='replace').strip()}") from None

    def json(self, path: str, body: bytes | None = None) -> dict:
        return json.loads(self.call(path, body))


def show(s: dict):
    t, m = s["turn"], s["mem"]
    print(f"{t['text'] or t['error'] or '（結果なし）'}")
    if t["reading"]:
        print(f"  読み: {t['reading']}")
    if t["error"]:
        print(f"  エラー: {t['error']}")
    print(f"  録音 {t['rec_s']}s / 認識 {t['asr_ms']} ms ({t['asr_s']}s 分) / 読み {t['yomi_ms']} ms / 声 {t['tts_ms']} ms (音声 {t['tts_s']}s)"
          f" / 声が出るまで {t['wait_ms']} ms")
    print(f"  空き: 内部 {m['free_int'] // 1024} KB (最小 {m['min_int'] // 1024}) PSRAM {m['free_psram'] / 1048576:.2f} MB"
          f" (最小 {m['min_psram'] / 1048576:.2f})")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--url", default=os.environ.get("CHIBI_AI_VOICECHANGE_URL"))
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("status")
    sub.add_parser("log")
    for name in ("say", "read"):
        p = sub.add_parser(name)
        p.add_argument("text")
        p.add_argument("--quiet", action="store_true")
    for name in ("asr", "talk", "verify"):
        p = sub.add_parser(name)
        p.add_argument("wavs", nargs="+")
        p.add_argument("--quiet", action="store_true")
        p.add_argument("--agc", action="store_true")
    sub.add_parser("record")
    p = sub.add_parser("save")
    p.add_argument("files", nargs="+", choices=["rec.wav", "tts.wav"])
    p = sub.add_parser("set")
    p.add_argument("--voice")
    p.add_argument("--volume", type=int)
    a = ap.parse_args()
    if not a.url:
        ap.error("--url か CHIBI_AI_VOICECHANGE_URL を指定してください")
    dev = Device(a.url)

    if a.cmd == "status":
        s = dev.json("/status")
        print(f"{s['phase']}: {s['message']} / 声 {s['voice']} / 音量 {s['volume']} / 回数 {s['turns']} エラー {s['errors']}"
              f" / 稼働 {s['uptime_s']} 秒 / ビルド {s['build']}")
        show(s)
    elif a.cmd == "log":
        print(dev.call("/log").decode("utf-8", "replace"), end="")
    elif a.cmd in ("say", "read"):
        show(dev.json(f"/{a.cmd}?play={int(not a.quiet)}", a.text.encode()))
    elif a.cmd in ("asr", "talk"):
        for w in a.wavs:
            show(dev.json(f"/{a.cmd}?play={int(not a.quiet)}&agc={int(a.agc)}", Path(w).read_bytes()))
    elif a.cmd == "record":
        show(dev.json("/record", b""))
    elif a.cmd == "save":
        for f in a.files:
            Path(f).write_bytes(dev.call("/" + f))
            print(f)
    elif a.cmd == "set":
        q = [f"{k}={v}" for k, v in (("voice", a.voice), ("volume", a.volume)) if v is not None]
        dev.json("/set?" + "&".join(q), b"")
    elif a.cmd == "verify":
        ok = 0
        for w in a.wavs:
            s = dev.json("/asr", Path(w).read_bytes())
            out = subprocess.run([HERE.parent / "host/build/asr_host", HERE.parent / "models.bin", w],
                                 capture_output=True, text=True, check=True).stdout
            host = {k: v.strip() for k, _, v in (line.partition(":") for line in out.splitlines())}
            same = s["turn"]["text"] == host["TEXT"] and s["turn"]["kana"] == host["KANA"]
            ok += same
            t = s["turn"]
            print(f"{'OK' if same else 'NG'} RTF {t['asr_ms'] / 1000 / t['rec_s']:.2f} {t['text']}" + ("" if same else f"\n   PC: {host['TEXT']}"))
        print(f"一致 {ok}/{len(a.wavs)}")
        return 0 if ok == len(a.wavs) else 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
