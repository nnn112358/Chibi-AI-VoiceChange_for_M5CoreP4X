// Chibi-AI-VoiceChange for M5Stack CoreP4X (ESP32-P4)
// Author: @nnn112358 (https://github.com/nnn112358)
// SPDX-License-Identifier: Apache-2.0
// 本体の画面とタッチ
#pragma once

namespace corep4x {
bool ui_begin();  // 状態が変わったら描き直すタスクを始める
void draw_ui();   // ui_begin の前（起動中）だけ、直接呼んでよい
void handle_touch(int x, int y);
}  // namespace corep4x
