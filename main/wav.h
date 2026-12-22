// Chibi-AI-VoiceChange for M5Stack CoreP4X (ESP32-P4)
// Author: @nnn112358 (https://github.com/nnn112358)
// SPDX-License-Identifier: Apache-2.0
// モノラル 16 ビット PCM の WAV。ESP32 に依存しない（host/test_main.cpp で試す）
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

namespace corep4x {

struct __attribute__((packed)) WavHeader {
    char riff[4] = {'R', 'I', 'F', 'F'};
    uint32_t size;
    char wave[8] = {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '};
    uint32_t fmt_size = 16;
    uint16_t format = 1, channels = 1;
    uint32_t rate, bytes_per_s;
    uint16_t align = 2, bits = 16;
    char data[4] = {'d', 'a', 't', 'a'};
    uint32_t data_size;

    WavHeader(int samples, int sample_rate)
        : size(36 + (uint32_t)samples * 2), rate(sample_rate), bytes_per_s(sample_rate * 2), data_size((uint32_t)samples * 2) {}
};
static_assert(sizeof(WavHeader) == 44);

// file の中の PCM の位置（バイト）とサンプル数を調べる。形式や rate が違えば false
bool find_pcm(const std::string &file, int rate, size_t &offset, int &samples);

}  // namespace corep4x
