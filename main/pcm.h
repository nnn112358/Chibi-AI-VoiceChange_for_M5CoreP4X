// Chibi-AI-VoiceChange for M5Stack CoreP4X (ESP32-P4)
// Author: @nnn112358 (https://github.com/nnn112358)
// SPDX-License-Identifier: Apache-2.0
// 録音の下ごしらえ: 声のある範囲を探す、音量をそろえる。ESP32 に依存しない（host/test_main.cpp で試す）
#pragma once
#include <cstdint>
#include <vector>

namespace corep4x {

struct VoiceRange {
    int from = 0, to = 0;  // 前後の余白を含むサンプルの範囲
    int loud_chunks = 0;   // 声とみなした 0.1 秒区間の数
    bool found = false;    // false なら無音（from と to は使わない）
};
VoiceRange find_voice(const int16_t *pcm, int n);

int peak_of(const int16_t *pcm, int n);
// ピークを最大値の 70% にそろえる倍率（1〜32 倍）
float peak_gain(int peak);
void scale_pcm(const int16_t *src, int n, float gain, std::vector<int16_t> &dst);

}  // namespace corep4x
