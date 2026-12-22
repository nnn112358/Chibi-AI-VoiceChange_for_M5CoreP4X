// Chibi-AI-VoiceChange for M5Stack CoreP4X (ESP32-P4)
// Author: @nnn112358 (https://github.com/nnn112358)
// SPDX-License-Identifier: Apache-2.0
#include "models.h"

#include "app_state.h"
#include "board_memory.h"

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <stdexcept>

namespace corep4x {

namespace {

constexpr const char *PARTITION = "model";
constexpr size_t ASR_SRAM_BYTES = 32 * 1024;

struct TtsLoad {
    chibi::ModelBuffer buf;
    std::string error;
    SemaphoreHandle_t done;
};

void load_tts_task(void *arg) {
    auto *l = static_cast<TtsLoad *>(arg);
    try {
        l->buf = chibi::load_model(PARTITION);
    } catch (const std::exception &e) {
        l->error = e.what();
    }
    xSemaphoreGive(l->done);
    vTaskDelete(nullptr);
}

}  // namespace

void load_models() {
    // 2 つのモデルを 2 コアで同時に展開する
    TtsLoad tts;
    tts.done = xSemaphoreCreateBinary();
    if (xTaskCreatePinnedToCore(load_tts_task, "load_tts", 8192, &tts, 5, nullptr, 1) != pdPASS)
        throw std::runtime_error("展開タスクを作れない");
    chibi_asr::ModelBuffer asr;
    std::string asr_error;
    try {
        asr = chibi_asr::load_model(PARTITION);
    } catch (const std::exception &e) {
        asr_error = e.what();
    }
    xSemaphoreTake(tts.done, portMAX_DELAY);  // tts はこの関数のスタックにあるので、必ず待つ
    vSemaphoreDelete(tts.done);
    if (!asr_error.empty()) throw std::runtime_error("chibi-asr: " + asr_error);
    if (!tts.error.empty()) throw std::runtime_error("chibi-tts: " + tts.error);
    log_heap("models unpacked");

    auto &st = app_state();
    st.asr = std::make_unique<chibi_asr::Recognizer>(std::move(asr), ASR_SRAM_BYTES, false);
    // TTS は内部 SRAM をほとんど使わない ECO で動かす（FAST+ECO の速さは FAST とほぼ同じ）
    st.tts = std::make_unique<chibi::ChibiTTS>(std::move(tts.buf), 0, true);
    if (!st.tts->has_voice(st.voice)) st.voice = st.tts->voices().at(0);
    log_heap("models ready");
}

}  // namespace corep4x
