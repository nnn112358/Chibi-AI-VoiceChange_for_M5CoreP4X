# LAN からのデバッグ（HTTP）

本体の画面の下に出る `http://<IP>/` で待ち受けます。ブラウザで開くと操作用のページ（`main/index.html`）が出ます。

**認証も暗号化もありません。同じネットワークの人は、録音を聞くことも、録音を始めることもできます。信頼できるネットワークでだけ使ってください。**

## パス

| 種類 | パス | 内容 |
|---|---|---|
| GET | `/status` | 状態、直近の結果、処理時間、メモリ（JSON） |
| GET | `/log` | 直近のログ 24 KB |
| GET | `/rec.wav` | 直近の録音（16 kHz）。無音を切り取る前のもの |
| GET | `/tts.wav` | 直近の合成音声（24 kHz） |
| POST | `/start` | 7 秒録音して読み上げる。すぐ応答する |
| POST | `/record` | `/start` と同じ処理を行い、終わってから結果を返す |
| POST | `/stop` | 読み上げを止める |
| POST | `/asr` | 本文の WAV を文字起こしする |
| POST | `/talk` | 本文の WAV を文字起こしし、読み上げる |
| POST | `/say` | 本文の文（UTF-8、2048 バイトまで）を読み上げる |
| POST | `/read` | 本文の文の読みとアクセントだけを調べる |
| POST | `/set?voice=mio&volume=50` | 声と音量（0〜255）。片方だけでもよい |

WAV は 16 kHz、モノラル、16 ビット PCM、20 秒までです。

## 追加の指定

| 指定 | 使えるパス | 意味 |
|---|---|---|
| `?play=0` | `/talk` `/say` | 合成だけ行い、スピーカーで鳴らさない |
| `?wait=0` | `/asr` `/talk` `/say` `/read` | すぐ応答する。結果は `/status` で見る |
| `?agc=1` | `/asr` `/talk` | マイクの録音と同じ扱いにする（無音の判定、切り取り、音量の調整） |

サーバは要求を 1 つずつ処理します。終わりを待つ要求（`/record` と、`?wait=0` のない `/asr` など）の間は、`/stop` や `/status` にも応答しません。

## 応答

結果は `/status` と同じ JSON です。

| 項目 | 意味 |
|---|---|
| `phase` | `boot` `idle` `recording` `recognizing` `reading` `synthesizing` `speaking` `failed` |
| `message` | 画面に出ている文 |
| `build` | ビルドの版と ELF のハッシュ |
| `voice` `voices` `volume` | 今の声、選べる声、音量 |
| `level_db` | 録音中の音量（dBFS） |
| `turn.text` `turn.kana` | 文字起こしと、chibi-asr の読み |
| `turn.reading` | chibi-yomi の読みとアクセント（`'` が下がり目、`/` が句の切れ目） |
| `turn.error` | 読み上げなかった理由やエラー。なければ空 |
| `turn.rec_s` `turn.asr_s` | 録音の長さと、無音を切り取って認識した長さ（秒） |
| `turn.asr_ms` `turn.yomi_ms` `turn.tts_ms` | 認識、読み、合成にかかった時間 |
| `turn.tts_s` | 合成した音声の長さ（秒） |
| `turn.wait_ms` | 録音の終わり（または要求の受け付け）から声が出るまで |
| `turns` `errors` | 起動してからの処理の回数とエラーの回数 |
| `uptime_s` `reset_reason` | 稼働時間と、ESP-IDF の `esp_reset_reason()` の値 |
| `mem.free_int` `largest_int` `min_int` | 内部メモリの空き、最大の連続領域、起動してからの最小の空き（バイト） |
| `mem.free_psram` `largest_psram` `min_psram` | PSRAM の同じ値 |

| 状態コード | 意味 |
|---|---|
| 400 | WAV の形式、本文の長さ、声の名前が正しくない |
| 409 | 処理中のため受け付けられない（`{"error":"busy","phase":"..."}`）。`/stop` は読み上げ中でないとき |

起動に失敗したときは `/`、`/status`、`/log` だけが使えます。

## コマンド

`tools/net_cmd.py` は上のパスを呼ぶだけの小さなツールです。URL は `--url` か環境変数 `CHIBI_AI_VOICECHANGE_URL` で渡します。

```sh
export CHIBI_AI_VOICECHANGE_URL=http://<IP>
uv run --no-project python tools/net_cmd.py status
uv run --no-project python tools/net_cmd.py say "こんにちは。"
uv run --no-project python tools/net_cmd.py save rec.wav tts.wav
```
