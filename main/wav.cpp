// Chibi-AI-VoiceChange for M5Stack CoreP4X (ESP32-P4)
// Author: @nnn112358 (https://github.com/nnn112358)
// SPDX-License-Identifier: Apache-2.0
#include "wav.h"

#include <algorithm>
#include <cstring>

namespace corep4x {

namespace {
template <class T>
T read_at(const std::string &s, size_t at) {
    T v;
    std::memcpy(&v, s.data() + at, sizeof(v));
    return v;
}
}  // namespace

bool find_pcm(const std::string &b, int rate, size_t &offset, int &samples) {
    if (b.size() < 12 || b.compare(0, 4, "RIFF") || b.compare(8, 4, "WAVE")) return false;
    bool supported = false;
    for (size_t p = 12; p + 8 <= b.size();) {
        const size_t body = p + 8, size = read_at<uint32_t>(b, p + 4);
        if (!b.compare(p, 4, "fmt ") && size >= 16 && body + 16 <= b.size()) {
            supported = read_at<uint16_t>(b, body) == 1 && read_at<uint16_t>(b, body + 2) == 1 &&
                        read_at<uint32_t>(b, body + 4) == (uint32_t)rate && read_at<uint16_t>(b, body + 14) == 16;
        } else if (!b.compare(p, 4, "data")) {
            offset = body;
            samples = (int)(std::min(size, b.size() - body) / 2);
            return supported && samples > 0;
        }
        if (size > b.size() - body) return false;
        p = body + size + (size & 1);
    }
    return false;
}

}  // namespace corep4x
