// Chibi-AI-VoiceChange for M5Stack CoreP4X (ESP32-P4)
// Author: @nnn112358 (https://github.com/nnn112358)
// SPDX-License-Identifier: Apache-2.0
#pragma once

namespace corep4x {
// Flash の models.bin を PSRAM に展開し、app_state の asr と tts を作る。失敗は std::runtime_error
void load_models();
}  // namespace corep4x
