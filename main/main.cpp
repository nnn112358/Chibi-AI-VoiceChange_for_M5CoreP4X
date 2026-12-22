// Chibi-AI-VoiceChange for M5Stack CoreP4X (ESP32-P4)
// Author: @nnn112358 (https://github.com/nnn112358)
// SPDX-License-Identifier: Apache-2.0
// 起動の順序と、タッチを読むメインループ
#include "app_state.h"
#include "audio.h"
#include "ethernet.h"
#include "http_server.h"
#include "logbuf.h"
#include "board_memory.h"
#include "models.h"
#include "talk.h"
#include "ui.h"

#include "chibi/kernels.h"
#include "chibi_asr/kernels.h"

#include <M5Unified.h>
#include <esp_app_desc.h>
#include <esp_log.h>
#include <esp_system.h>
#include <freertos/task.h>

#include <stdexcept>

namespace corep4x {

namespace {

const char *TAG = "main";

void begin_board() {
    auto cfg = M5.config();
    cfg.internal_mic = true;
    cfg.internal_spk = true;
    M5.begin(cfg);
    M5.Speaker.end();
    M5.Display.setRotation(0);
    draw_ui();
    log_heap("boot");
}

void begin_inference() {
    const bool pie = chibi_asr::pie_self_test(false) && chibi::pie_self_test(false);
    ESP_LOGI(TAG, "PIE self-test: %s", pie ? "ok" : "FAILED (C kernels)");
    chibi_asr::set_num_threads(2);
    chibi::set_num_threads(2);
    set_phase(Phase::BOOT, "モデルを展開しています");
    draw_ui();
    try {
        const int64_t t0 = chibi::now_us();
        load_models();
        ESP_LOGI(TAG, "models ready in %.2f s", (chibi::now_us() - t0) / 1e6);
        if (!audio_begin()) throw std::runtime_error("マイクを使えない");
        if (!talk_begin()) throw std::runtime_error("処理タスクを作れない");
        app_state().ready = true;
        set_phase(Phase::IDLE, "待機中");
    } catch (const std::exception &e) {
        ESP_LOGE(TAG, "boot: %s", e.what());
        set_phase(Phase::FAILED, e.what());
    }
}

}  // namespace

}  // namespace corep4x

extern "C" void app_main() {
    using namespace corep4x;
    reserve_lp_ram();
    logbuf_begin();
    ESP_LOGI(TAG, "Chibi-AI-VoiceChange %s, reset reason %d", esp_app_get_elf_sha256_str(), (int)esp_reset_reason());
    begin_board();
    begin_inference();
    // 起動に失敗しても、画面と LAN で理由を見られるようにする
    if (!ui_begin()) ESP_LOGE(TAG, "ui task failed");
    if (ethernet_begin()) http_begin();
    log_heap("running");

    while (true) {
        M5.update();
        const auto t = M5.Touch.getDetail();
        if (t.wasClicked()) handle_touch(t.x, t.y);
        if (app_state().phase == Phase::RECORDING && rec_full()) finish_recording();
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}
