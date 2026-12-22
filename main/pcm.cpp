// Chibi-AI-VoiceChange for M5Stack CoreP4X (ESP32-P4)
// Author: @nnn112358 (https://github.com/nnn112358)
// SPDX-License-Identifier: Apache-2.0
#include "pcm.h"

#include "audio.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace corep4x {

namespace {

// 声とみなす音量（0.1 秒ごとの RMS）と、それを超える区間の最少数。2026-12-22 の実測では、3 番目に大きい区間が
// 無音の録音で 89 以下、声の録音で 246 以上だった。1〜2 区間だけの音（画面に触れた音など）は声と数えない
constexpr double VOICE_RMS = 130.0;
constexpr int VOICE_CHUNKS = 3;

// 声の前後に残す長さ。短くすると文の頭を聞き落とす（docs/PLAN.md）
constexpr int KEEP_BEFORE = 8 * REC_CHUNK, KEEP_AFTER = 5 * REC_CHUNK;

// 直流分を除いた平均パワー
double power(const int16_t *pcm, int n) {
    double sum = 0, sq = 0;
    for (int i = 0; i < n; i++) {
        sum += pcm[i];
        sq += (double)pcm[i] * pcm[i];
    }
    const double mean = sum / n;
    return sq / n - mean * mean;
}

}  // namespace

VoiceRange find_voice(const int16_t *pcm, int n) {
    VoiceRange r;
    int first = 0, last = 0;
    for (int at = 0; at + REC_CHUNK <= n; at += REC_CHUNK) {
        if (power(pcm + at, REC_CHUNK) <= VOICE_RMS * VOICE_RMS) continue;
        if (r.loud_chunks++ == 0) first = at;
        last = at + REC_CHUNK;
    }
    r.from = std::max(0, first - KEEP_BEFORE);
    r.to = std::min(n, last + KEEP_AFTER);
    r.found = r.loud_chunks >= VOICE_CHUNKS;
    return r;
}

int peak_of(const int16_t *pcm, int n) {
    int peak = 0;
    for (int i = 0; i < n; i++) peak = std::max(peak, std::abs((int)pcm[i]));
    return peak;
}

float peak_gain(int peak) { return peak <= 0 ? 1.0f : std::clamp(0.7f * 32767.0f / (float)peak, 1.0f, 32.0f); }

void scale_pcm(const int16_t *src, int n, float gain, std::vector<int16_t> &dst) {
    dst.resize(n);
    for (int i = 0; i < n; i++) dst[i] = (int16_t)std::clamp(std::lrintf((float)src[i] * gain), -32768L, 32767L);
}

}  // namespace corep4x
