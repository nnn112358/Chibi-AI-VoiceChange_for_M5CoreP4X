// Chibi-AI-VoiceChange for M5Stack CoreP4X (ESP32-P4)
// Author: @nnn112358 (https://github.com/nnn112358)
// SPDX-License-Identifier: Apache-2.0
// main/pcm.cpp と main/wav.cpp の単体テスト（ctest --test-dir host/build）
#include "audio.h"
#include "pcm.h"
#include "wav.h"

#include <cstdio>
#include <cstring>

using namespace corep4x;

static int g_failed = 0;
#define CHECK(x) \
    do { \
        if (!(x)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); g_failed++; } \
    } while (0)

// [from, to) の 0.1 秒区間だけ、振幅 amp の矩形波を入れる。dc は全体に足す
static std::vector<int16_t> tone(int chunks, int from, int to, int amp, int dc = 0) {
    std::vector<int16_t> x(chunks * REC_CHUNK, (int16_t)dc);
    for (int i = from * REC_CHUNK; i < to * REC_CHUNK; i++) x[i] = (int16_t)(dc + (i / 20 % 2 ? amp : -amp));
    return x;
}

static void test_find_voice() {
    auto find = [](const std::vector<int16_t> &x) { return find_voice(x.data(), (int)x.size()); };
    CHECK(!find(tone(70, 0, 0, 0)).found);
    CHECK(!find(tone(70, 0, 70, 130)).found);        // しきい値ちょうどは声としない
    CHECK(!find(tone(70, 0, 0, 0, 2000)).found);     // 直流のずれは音ではない
    CHECK(!find(tone(70, 30, 32, 5000)).found);      // 0.2 秒だけの大きな音
    CHECK(!find_voice(nullptr, 0).found);
    const VoiceRange v = find(tone(70, 20, 40, 300));
    CHECK(v.found && v.loud_chunks == 20);
    CHECK(v.from == 12 * REC_CHUNK && v.to == 45 * REC_CHUNK);
    const VoiceRange all = find(tone(70, 0, 70, 300));  // 余白は録音の外へ出ない
    CHECK(all.from == 0 && all.to == 70 * REC_CHUNK);
}

static void test_gain() {
    const int16_t x[] = {100, -32768, 5};
    CHECK(peak_of(x, 3) == 32768);
    CHECK(peak_gain(0) == 1.0f && peak_gain(32767) == 1.0f && peak_gain(1) == 32.0f);
    std::vector<int16_t> y;
    scale_pcm(x, 3, 2.0f, y);
    CHECK(y.size() == 3 && y[0] == 200 && y[1] == -32768 && y[2] == 10);
}

static std::string wav(int samples, int rate) {
    const WavHeader h(samples, rate);
    return std::string(reinterpret_cast<const char *>(&h), sizeof(h)) + std::string(samples * 2, 'x');
}

static void test_find_pcm() {
    size_t off = 0;
    int n = 0;
    const std::string ok = wav(100, 16000);
    CHECK(find_pcm(ok, 16000, off, n) && off == 44 && n == 100);
    CHECK(!find_pcm(wav(100, 24000), 16000, off, n));
    CHECK(!find_pcm(wav(0, 16000), 16000, off, n));
    CHECK(!find_pcm("", 16000, off, n) && !find_pcm(std::string(100, 'x'), 16000, off, n));
    for (size_t len = 0; len < 46; len++) CHECK(!find_pcm(ok.substr(0, len), 16000, off, n));
    CHECK(find_pcm(ok.substr(0, 144), 16000, off, n) && n == 50);  // 途中で切れたら、ある分だけ
    std::string extra = ok;                                           // 奇数長の別チャンクを挟む
    extra.insert(36, std::string("LIST\x03\0\0\0abc\0", 12));
    CHECK(find_pcm(extra, 16000, off, n) && off == 56 && n == 100);
    std::string stereo = ok, huge = ok;
    stereo[22] = 2;
    CHECK(!find_pcm(stereo, 16000, off, n));
    std::memset(&huge[16], 0xff, 4);  // fmt の長さが壊れている
    CHECK(!find_pcm(huge, 16000, off, n));
}

int main() {
    test_find_voice();
    test_gain();
    test_find_pcm();
    std::puts(g_failed ? "FAILED" : "ok");
    return g_failed != 0;
}
