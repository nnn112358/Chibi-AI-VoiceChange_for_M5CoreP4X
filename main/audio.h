// Chibi-AI-VoiceChange for M5Stack CoreP4X (ESP32-P4)
// Author: @nnn112358 (https://github.com/nnn112358)
// SPDX-License-Identifier: Apache-2.0
// マイク (ES7210) とスピーカー (ES8311) は I2S0 を共有するので、どちらか一方だけを動かす
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace corep4x {

constexpr int REC_RATE = 16000;
constexpr int REC_SECONDS = 7;       // マイク録音の長さ（固定）
constexpr int WAV_MAX_SECONDS = 20;  // LAN から送れる音声の上限
constexpr int REC_CHUNK = REC_RATE / 10;  // 0.1 秒
constexpr int REC_LEN = REC_RATE * REC_SECONDS;
constexpr int REC_CAP = REC_RATE * WAV_MAX_SECONDS;
static_assert(REC_LEN % REC_CHUNK == 0 && REC_LEN <= REC_CAP);
constexpr int VOICE_RATE = 24000;
constexpr int VOICE_CAP = VOICE_RATE * 40;

bool audio_begin();

// ---- 録音
void rec_start();
int rec_stop();          // 録音を止め、DMA の完了を待つ。戻り値はサンプル数
bool rec_full();         // REC_SECONDS 秒を録音の列に入れ終えた
int rec_safe_samples();  // DMA が書き終えたサンプル数
int16_t *rec_buffer();
void rec_load(const int16_t *pcm, int n);  // LAN から送られた音声を rec_buffer に置く
float rec_level_db();

// ---- 再生。voice_buffer に書いた音声を順に鳴らす
int16_t *voice_buffer();
std::atomic<int> &voice_samples();
void play_begin();                    // マイクを止めてスピーカーを動かす
void play_push(int from, int count);  // voice_buffer の一部を再生列に加える（列が空くまで待つ）
void play_end();                      // 鳴り終わるのを待ち、マイクに戻す
void play_abort();                    // 別タスクから再生を打ち切る
bool play_aborted();

}  // namespace corep4x
