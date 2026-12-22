// Chibi-AI-VoiceChange for M5Stack CoreP4X (ESP32-P4)
// Author: @nnn112358 (https://github.com/nnn112358)
// SPDX-License-Identifier: Apache-2.0
// すべてのタスクが見る状態。画面と LAN の /status はここから作る
#pragma once
#include "chibi/chibi.h"
#include "chibi_asr/chibi_asr.h"

#include <atomic>
#include <memory>
#include <mutex>
#include <string>

namespace corep4x {

enum class Phase : int { BOOT, IDLE, RECORDING, RECOGNIZING, READING, SYNTHESIZING, SPEAKING, FAILED };
const char *phase_name(Phase p);

// 直近の 1 回分の結果
struct Turn {
    int id = 0;
    std::string text;     // 認識文、または LAN で送られた文
    std::string kana;     // chibi-asr の読み
    std::string reading;  // chibi-yomi の読みとアクセント
    std::string error;
    double rec_s = 0, asr_s = 0, asr_ms = 0, yomi_ms = 0, tts_ms = 0, tts_s = 0;
    double wait_ms = 0;   // 録音の終わりから声が出るまで
};

struct AppState {
    // 起動時に作り、あとは talk のワーカーだけが推論に使う
    std::unique_ptr<chibi_asr::Recognizer> asr;
    std::unique_ptr<chibi::ChibiTTS> tts;

    std::atomic<bool> ready{false};  // モデルとマイクの準備ができた
    std::atomic<Phase> phase{Phase::BOOT};
    std::atomic<bool> ui_dirty{true};
    std::atomic<int> volume{50};     // 0〜255
    std::atomic<int> turns{0}, errors{0};

    std::mutex mtx;  // 以下の文字列と Turn を守る
    std::string message = "起動中...";
    std::string voice = "yamato";
    Turn turn;
};

AppState &app_state();
void set_phase(Phase p, const std::string &message);
Turn copy_turn();

}  // namespace corep4x
