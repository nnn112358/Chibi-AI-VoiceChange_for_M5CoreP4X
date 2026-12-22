// Chibi-AI-VoiceChange for M5Stack CoreP4X (ESP32-P4)
// Author: @nnn112358 (https://github.com/nnn112358)
// SPDX-License-Identifier: Apache-2.0
#include "chibi_worker/worker.h"

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

namespace chibi_worker {

namespace {

// スタックは静的に置く。ヒープから取ると LP RAM（0x50108000〜）に入ることがあり、PIE の 128 ビット
// ストアは LP RAM に書けず Store access fault になる（2026-12-22 に実機で確認）
constexpr size_t STACK = 24576;
alignas(16) StackType_t g_stack[STACK];
StaticTask_t g_tcb;
StaticSemaphore_t g_start_buf, g_done_buf;
SemaphoreHandle_t g_start = nullptr, g_done = nullptr;
const std::function<void()> *g_job = nullptr;

void loop(void *) {
    while (true) {
        xSemaphoreTake(g_start, portMAX_DELAY);
        (*g_job)();
        xSemaphoreGive(g_done);
    }
}

}  // namespace

void run_pair(const std::function<void()> &fn0, const std::function<void()> &fn1) {
    if (!g_start) {
        g_done = xSemaphoreCreateBinaryStatic(&g_done_buf);
        g_start = xSemaphoreCreateBinaryStatic(&g_start_buf);
        xTaskCreateStaticPinnedToCore(loop, "infer1", STACK, nullptr, 5, g_stack, &g_tcb, 1);
    }
    g_job = &fn1;
    xSemaphoreGive(g_start);
    fn0();
    xSemaphoreTake(g_done, portMAX_DELAY);
}

}  // namespace chibi_worker
