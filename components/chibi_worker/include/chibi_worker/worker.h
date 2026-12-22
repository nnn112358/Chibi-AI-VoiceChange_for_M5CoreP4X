// Chibi-AI-VoiceChange for M5Stack CoreP4X (ESP32-P4)
// Author: @nnn112358 (https://github.com/nnn112358)
// SPDX-License-Identifier: Apache-2.0
// chibi-asr と chibi-tts が共有する、もう片方のコア（コア 1）の補助タスク。推論は同時に 1 つしか走らない
#pragma once
#include <functional>

namespace chibi_worker {

// fn1 をコア 1 で、fn0 を呼び出し元で同時に実行し、両方の終わりを待つ。コア 0 から呼ぶ
void run_pair(const std::function<void()> &fn0, const std::function<void()> &fn1);

}  // namespace chibi_worker
