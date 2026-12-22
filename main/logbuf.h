// Chibi-AI-VoiceChange for M5Stack CoreP4X (ESP32-P4)
// Author: @nnn112358 (https://github.com/nnn112358)
// SPDX-License-Identifier: Apache-2.0
// ESP_LOG の出力を PSRAM のリングバッファにも残し、LAN の /log で読めるようにする
#pragma once
#include <string>

namespace corep4x {
void logbuf_begin();
std::string logbuf_text();
}  // namespace corep4x
