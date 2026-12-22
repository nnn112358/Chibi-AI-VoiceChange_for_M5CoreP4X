// Chibi-AI-VoiceChange for M5Stack CoreP4X (ESP32-P4)
// Author: @nnn112358 (https://github.com/nnn112358)
// SPDX-License-Identifier: Apache-2.0
// 録音 → chibi-asr → chibi-yomi → chibi-tts → 再生。推論は 1 本のワーカーが順に行う
#pragma once
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include <cstdint>
#include <string>

namespace corep4x {

enum class Source {
    TEXT,    // Job::text
    WAV,     // rec_buffer の音声をそのまま
    MIC,     // rec_buffer の音声。無音なら打ち切り、前後の無音を切り取って音量をそろえる
    REPLAY,  // 直近の合成音声をもう一度鳴らすだけ（goal は使わない）
};
enum class Goal { TEXT, READING, VOICE };  // どこまで行うか: 文字起こし / 読みとアクセント / 合成

struct Job {
    Source source = Source::TEXT;
    Goal goal = Goal::VOICE;
    bool play = true;  // 合成した声をスピーカーで鳴らす
    std::string text;
    int64_t t_submit = 0;              // 待ち時間の起点。0 なら受け付けた時刻
    SemaphoreHandle_t done = nullptr;  // あれば、終わったときに渡す
};

bool talk_begin();
// 待機中なら処理を始める。忙しければ false。pcm があれば、受け付けたときに rec_buffer へ写す
bool submit(const Job &job, const int16_t *pcm = nullptr, int samples = 0);
bool start_recording(SemaphoreHandle_t done = nullptr);  // REC_SECONDS 秒録音する。done は読み上げまで終わったら渡す
void finish_recording();  // 録り終えたら呼ぶ。認識と読み上げへ進む

}  // namespace corep4x
