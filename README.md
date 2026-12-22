# Chibi-AI-VoiceChange for M5Stack CoreP4X

話した言葉を文字起こしし、別の声で読み上げます。すべて CoreP4X（ESP32-P4）の中で処理し、microSD も PC も使いません。

マイク → chibi-asr（文字起こし）→ chibi-yomi（読みとアクセント）→ chibi-tts（声）→ スピーカー

| 文書 | 内容 |
|---|---|
| この README | 使い方、ビルド、試験 |
| [docs/LAN_API.md](docs/LAN_API.md) | LAN からのデバッグ（HTTP のパスと JSON） |
| [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) | ソースの構成、処理の流れ、タスク、変更するときの注意 |
| [docs/MEMORY.md](docs/MEMORY.md) | Flash、PSRAM、内部メモリの使用状況 |
| [docs/PLAN.md](docs/PLAN.md) | 計画、決めたこと、実装の履歴、測定結果、残っていること |

## 使い方

1. 「● 話す（7秒）」を押して話します。録音は 7 秒で自動的に終わります。
2. 文字起こしの結果が表示され、そのまま読み上げが始まります（録音の終わりから 4〜5 秒）。
3. 「もう一度」で同じ音声を再生します。上のボタンで声（yamato / mio）と音量（切 / 小 / 中 / 大）を変えられます。

声が入っていなければ「声が聞こえませんでした」と表示し、読み上げません。
声と音量は、電源を入れ直すと既定（yamato、50 / 255）に戻ります。

## よく変える設定

| 変えたいもの | 場所 |
|---|---|
| 録音の長さ（7 秒） | `main/audio.h` の `REC_SECONDS`。`main/index.html` と `tools/` の説明文は別に直す |
| 無音とみなす音量（130） | `main/pcm.cpp` の `VOICE_RMS`。小さな声が無視されるときは下げる |
| 声の前後に残す長さ（0.8 秒 / 0.5 秒） | `main/pcm.cpp` の `KEEP_BEFORE`、`KEEP_AFTER` |
| 起動時の声と音量 | `main/app_state.h` の `voice`、`volume` |

## LAN からのデバッグ

LAN ケーブルをつなぐと、画面の下に URL が出ます。ブラウザで開くと、状態、メモリ、処理時間、ログ、録音と合成音声を確認できます。

**認証はありません。同じネットワークの人は録音を聞き、録音を始めることもできます。信頼できるネットワークでだけ使ってください。**

```sh
uv run --no-project python tools/net_cmd.py --url http://<IP> status
```

## ビルドと書き込み

必要なもの: ESP-IDF v5.5、`uv`、CMake、C++ コンパイラ、zlib の開発用ファイル。

```sh
# 公式の重みを取得して models.bin を作る
hf download simulacra-inc/chibi-asr model.safetensors config.json --local-dir weights/asr
hf download simulacra-inc/chibi-tts model.safetensors config.json --local-dir weights/chibi/tts
hf download simulacra-inc/chibi-yomi model.safetensors config.json words.tsv --local-dir weights/chibi/yomi
tools/build_models.sh weights/asr weights/chibi

. ~/esp/esp-idf/export.sh
idf.py -p /dev/ttyACM0 flash
esptool.py --chip esp32p4 -p /dev/ttyACM0 -b 921600 write_flash 0x1E0000 models.bin
```

`models.bin` の書き込みは、最初と、モデルを変えたときだけ必要です。

## 試験

| 試験 | コマンド |
|---|---|
| 無音判定と WAV の単体テスト（PC） | `cmake -S host -B host/build && cmake --build host/build -j && ctest --test-dir host/build` |
| 実機と PC の認識結果が同じか | `uv run --no-project python tools/net_cmd.py --url http://<IP> verify --quiet a.wav ...` |
| PC のスピーカーから流し、本体のマイクで録る | `uv run --no-project python tools/mic_test.py --url http://<IP> --save DIR a.wav ...` |

マイクの試験で流す音声（16 kHz モノラル、6.5 秒以内）は、次のツールで作れます。使い方は各ファイルの先頭にあります。

| ツール | 音声合成 |
|---|---|
| `tools/qwen3tts_wav.py` | Qwen3-TTS（GPU を使う） |
| `tools/sbv2_wav.py` | Style-Bert-VITS2 |
| `tools/sanotts_wav.sh` | sanoTTS-jp |
| `tools/piper_wav.sh` | piper-plus |

## モデル

16 MB の Flash に収めるため、公式の重みを再学習せずに小さくしています。

| | Flash 上の大きさ | 変えた点 |
|---|---:|---|
| chibi-asr | 8.82 MB | デコーダなし（CTC のみ）、重み 12 段階 |
| chibi-tts + chibi-yomi | 5.98 MB | 重み 8 段階、埋め込み表 15 段階 |

文字誤り率（FLEURS 日本語 80 件、PC で測定）は、元の chibi-asr の 9.2% に対して 11.9% です。
読みは、4 ビット版と 85 文中 77 文で一致します（アクセントまで含めると 72 文）。
`docs/samples` に、削った版（`_reduced`）と 4 ビット版（`_4bit`）の合成音声があります。

## ライセンスと謝辞

- このリポジトリのソースは Apache-2.0（[LICENSE](LICENSE)）です。
- 元のモデルとアルゴリズムは simulacra-inc の [chibi-asr](https://github.com/simulacra-inc/chibi-asr)、[chibi-tts](https://github.com/simulacra-inc/chibi-tts)、[chibi-yomi](https://github.com/simulacra-inc/chibi-yomi) です。重みは Apache-2.0 で、このリポジトリには含めていません。`models.bin` は、その重みを上の表のとおり変更したものです。
- 推論エンジンは [Chibi-ASR_for_M5CoreP4X](https://github.com/nnn112358/Chibi-ASR_for_M5CoreP4X) と [Chibi-TTS_for_M5CoreP4X](https://github.com/nnn112358/Chibi-TTS_for_M5CoreP4X) をもとにしています。
- 画面、マイク、スピーカーには [M5Unified](https://github.com/m5stack/M5Unified) / M5GFX（MIT）を使っています。
- 試験用に使う音声合成のモデルには、それぞれの利用条件があります。
