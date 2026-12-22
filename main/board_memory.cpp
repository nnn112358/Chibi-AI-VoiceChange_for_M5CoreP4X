// Chibi-AI-VoiceChange for M5Stack CoreP4X (ESP32-P4)
// Author: @nnn112358 (https://github.com/nnn112358)
// SPDX-License-Identifier: Apache-2.0
#include "board_memory.h"

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <cstdint>

namespace corep4x {

namespace {
uint8_t *g_lp = nullptr;  // 押さえた中で一番大きい塊の、まだ使っていない部分
size_t g_lp_left = 0;
}  // namespace

void reserve_lp_ram() {
    size_t n;
    while ((n = heap_caps_get_largest_free_block(MALLOC_CAP_RTCRAM)) >= 16) {
        auto *p = static_cast<uint8_t *>(heap_caps_malloc(n, MALLOC_CAP_RTCRAM));
        if (!p) break;
        if (n > g_lp_left) { g_lp = p; g_lp_left = n; }
    }
}

bool create_lp_task(void (*fn)(void *), const char *name, size_t stack, int priority, int core) {
    auto *tcb = static_cast<StaticTask_t *>(heap_caps_malloc(sizeof(StaticTask_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
    const size_t skip = (16 - (uintptr_t)g_lp % 16) % 16;
    if (!tcb || !g_lp || g_lp_left < stack + skip) return false;
    auto *mem = reinterpret_cast<StackType_t *>(g_lp + skip);
    g_lp += stack + skip;
    g_lp_left -= stack + skip;
    return xTaskCreateStaticPinnedToCore(fn, name, stack, nullptr, priority, mem, tcb, core) != nullptr;
}

void log_heap(const char *where) {
    ESP_LOGI("memory", "%s: free int=%u (largest %u) psram=%u (min %u)", where,
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
             (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM));
}

}  // namespace corep4x
