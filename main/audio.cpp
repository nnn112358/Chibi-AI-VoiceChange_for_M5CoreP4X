// Chibi-AI-VoiceChange for M5Stack CoreP4X (ESP32-P4)
// Author: @nnn112358 (https://github.com/nnn112358)
// SPDX-License-Identifier: Apache-2.0
#include "audio.h"

#include "app_state.h"
#include "board_memory.h"

#include <M5Unified.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <freertos/task.h>

#include <algorithm>
#include <cmath>

namespace corep4x {

namespace {
const char *TAG = "audio";
int16_t *g_rec = nullptr, *g_voice = nullptr;
std::atomic<bool> g_want{false}, g_full{false}, g_in_record{false}, g_abort{false};
std::atomic<int> g_queued{0}, g_safe{0}, g_voice_n{0};
std::atomic<float> g_level{-90.0f};

void update_level(const int16_t *p, int n) {
    int64_t acc = 0;
    for (int i = 0; i < n; i++) acc += (int32_t)p[i] * p[i];
    const float rms = std::sqrt((float)acc / (float)std::max(1, n)) / 32768.0f;
    g_level = 20.0f * std::log10(std::max(rms, 1e-5f));
}

// M5.Mic.record() はキュー 2 段: 呼び出しが返った時点で 2 つ前のチャンクは書き込み完了
void rec_task(void *) {
    while (true) {
        g_in_record = true;
        if (!g_want) {
            g_in_record = false;
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }
        const int q = g_queued;
        if (q + REC_CHUNK > REC_LEN) {
            g_want = false;
            g_full = true;
            continue;
        }
        if (M5.Mic.record(g_rec + q, REC_CHUNK, REC_RATE)) {
            g_queued = q + REC_CHUNK;
            const int safe = std::max(0, q - REC_CHUNK);
            if (safe > g_safe) {
                update_level(g_rec + safe - REC_CHUNK, REC_CHUNK);
                g_safe = safe;
            }
        } else {
            vTaskDelay(1);
        }
    }
}
}  // namespace

bool audio_begin() {
    g_rec = static_cast<int16_t *>(heap_caps_calloc(REC_CAP, sizeof(int16_t), MALLOC_CAP_SPIRAM));
    g_voice = static_cast<int16_t *>(heap_caps_calloc(VOICE_CAP, sizeof(int16_t), MALLOC_CAP_SPIRAM));
    if (!g_rec || !g_voice) return false;
    // M5Unified の既定（優先度 2、DMA 64 ms）では、優先度 5 で両コアを使う推論中に音が欠ける
    // （Chibi-ASR での実測: 録音の 64〜67% しか残らなかった）
    auto mc = M5.Mic.config();
    mc.sample_rate = REC_RATE;
    mc.task_priority = 7;
    mc.dma_buf_len = 256;
    mc.dma_buf_count = 16;
    M5.Mic.config(mc);
    auto sc = M5.Speaker.config();
    sc.task_priority = 7;
    sc.dma_buf_len = 256;
    sc.dma_buf_count = 16;
    M5.Speaker.config(sc);
    if (!M5.Mic.begin()) return false;
    return create_lp_task(rec_task, "rec", 4096, 6, 1);
}

void rec_start() {
    g_queued = 0;
    g_safe = 0;
    g_full = false;
    g_level = -90.0f;
    g_want = true;
}

int rec_stop() {
    g_want = false;
    while (g_in_record) vTaskDelay(1);  // rec_task が最後の record() から抜けるのを待つ
    while (M5.Mic.isRecording()) vTaskDelay(pdMS_TO_TICKS(5));
    g_safe = g_queued.load();
    return g_safe;
}

bool rec_full() { return g_full; }
int rec_safe_samples() { return g_safe; }
int16_t *rec_buffer() { return g_rec; }
void rec_load(const int16_t *pcm, int n) {
    std::copy_n(pcm, std::min(n, REC_CAP), g_rec);
    g_safe = std::min(n, REC_CAP);
}
float rec_level_db() { return g_level; }

int16_t *voice_buffer() { return g_voice; }
std::atomic<int> &voice_samples() { return g_voice_n; }

void play_begin() {
    g_abort = false;
    M5.Mic.end();
    if (!M5.Speaker.begin()) ESP_LOGE(TAG, "speaker begin failed");
    M5.Speaker.setVolume((uint8_t)app_state().volume.load());
}

void play_push(int from, int count) {
    while (!g_abort && M5.Speaker.isPlaying(0) >= 2) vTaskDelay(pdMS_TO_TICKS(5));
    if (!g_abort && count > 0) M5.Speaker.playRaw(g_voice + from, count, VOICE_RATE, false, 1, 0, false);
}

void play_end() {
    while (!g_abort && M5.Speaker.isPlaying()) vTaskDelay(pdMS_TO_TICKS(10));
    if (g_abort) M5.Speaker.stop();
    else vTaskDelay(pdMS_TO_TICKS(120));  // DMA に残った末尾
    M5.Speaker.end();
    if (!M5.Mic.begin()) ESP_LOGE(TAG, "mic begin failed");
}

void play_abort() { g_abort = true; }
bool play_aborted() { return g_abort; }

}  // namespace corep4x
