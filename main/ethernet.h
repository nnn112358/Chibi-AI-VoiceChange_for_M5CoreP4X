// Chibi-AI-VoiceChange for M5Stack CoreP4X (ESP32-P4)
// Author: @nnn112358 (https://github.com/nnn112358)
// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <string>

namespace corep4x {
bool ethernet_begin();  // アドレスは DHCP で後から決まる
std::string net_ip();   // 未接続なら "-"
}  // namespace corep4x
