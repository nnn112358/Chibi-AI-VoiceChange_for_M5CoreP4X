// Chibi-AI-VoiceChange for M5Stack CoreP4X (ESP32-P4)
// Author: @nnn112358 (https://github.com/nnn112358)
// SPDX-License-Identifier: Apache-2.0
#include "logbuf.h"

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace corep4x {

namespace {
constexpr size_t CAP = 24 * 1024;
char *g_buf = nullptr;
size_t g_total = 0;
SemaphoreHandle_t g_lock = nullptr;
vprintf_like_t g_prev = nullptr;

int hook(const char *fmt, va_list ap) {
    va_list copy;
    va_copy(copy, ap);
    char line[384];
    int n = std::vsnprintf(line, sizeof(line), fmt, copy);
    va_end(copy);
    n = std::clamp(n, 0, (int)sizeof(line) - 1);
    if (xSemaphoreTake(g_lock, pdMS_TO_TICKS(20)) == pdTRUE) {
        for (int i = 0; i < n; i++) g_buf[g_total++ % CAP] = line[i];
        xSemaphoreGive(g_lock);
    }
    return g_prev(fmt, ap);
}
}  // namespace

void logbuf_begin() {
    g_buf = static_cast<char *>(heap_caps_malloc(CAP, MALLOC_CAP_SPIRAM));
    g_lock = xSemaphoreCreateMutex();
    if (g_buf && g_lock) g_prev = esp_log_set_vprintf(hook);
}

std::string logbuf_text() {
    if (!g_prev) return "";
    std::string s;
    s.reserve(CAP);
    xSemaphoreTake(g_lock, portMAX_DELAY);
    const size_t n = std::min(g_total, CAP);
    for (size_t i = g_total - n; i < g_total; i++) s += g_buf[i % CAP];
    xSemaphoreGive(g_lock);
    if (g_total > CAP) s.erase(0, s.find('\n') + 1);  // 途中で切れた最初の行
    return s;
}

}  // namespace corep4x
