// Chibi-AI-VoiceChange for M5Stack CoreP4X (ESP32-P4)
// Author: @nnn112358 (https://github.com/nnn112358)
// SPDX-License-Identifier: Apache-2.0
#include "ui.h"

#include "app_state.h"
#include "audio.h"
#include "ethernet.h"
#include "board_memory.h"
#include "talk.h"

#include <M5Unified.h>
#include <freertos/task.h>

#include <algorithm>
#include <cstdio>
#include <vector>

namespace corep4x {
namespace {

constexpr uint32_t BG = 0x10141Cu, HEADER = 0x161D2Au, CARD = 0x1B2230u, ACCENT = 0x3B82F6u, OK = 0x22C55Eu,
                   WARN = 0xF59E0Bu, ERR = 0xEF4444u, TEXT = 0xF1F5F9u, SUB = 0x94A3B8u, REC = 0xDC2626u,
                   GRAY = 0x334155u;

// フォントは Flash を節約するため 1 種類だけ使う（1 つ 160〜280 KB）
const auto &FONT = fonts::lgfxJapanGothic_20;

// ---------------------------------------------------------------- 配置。描画とタッチの両方で使う

struct Rect { int x, y, w, h; };
constexpr int HEADER_H = 56, MARGIN = 12, TEXT_X = 22, TOUCH_PAD = 4;
constexpr Rect VOICE_BUTTON{222, 10, 118, 36}, VOLUME_BUTTON{348, 10, 120, 36};

Rect replay_button() { return {M5.Display.width() - MARGIN - 140, M5.Display.height() - 76, 140, 64}; }
Rect main_button(bool with_replay) {
    const int right = with_replay ? replay_button().x - 10 : M5.Display.width() - MARGIN;
    return {MARGIN, M5.Display.height() - 76, right - MARGIN, 64};
}
bool can_replay() { return app_state().phase == Phase::IDLE && voice_samples() > 0; }

// 音量ボタンは「切 → 小 → 中 → 大」と回る。LAN で決めた途中の値は、近い段として扱う
struct VolumeStep { int value; const char *label; };
constexpr VolumeStep VOLUMES[] = {{0, "音量 切"}, {50, "音量 小"}, {120, "音量 中"}, {200, "音量 大"}};
constexpr int VOLUME_STEPS = std::size(VOLUMES);

int volume_step(int v) {
    if (v == 0) return 0;
    int i = 1;
    while (i + 1 < VOLUME_STEPS && v >= (VOLUMES[i].value + VOLUMES[i + 1].value) / 2) i++;
    return i;
}

// ---------------------------------------------------------------- 描画の部品

int utf8_len(unsigned char c) { return c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1; }

// 幅 w で折り返し、入りきらなければ末尾の行を優先して描く（録音中に新しい字幕が見えるように）
void draw_wrapped(M5Canvas &d, const std::string &s, int x, int y, int w, int line_h, size_t max_lines) {
    std::vector<std::string> lines(1);
    int width = 0;
    for (size_t i = 0; i < s.size();) {
        const std::string ch = s.substr(i, utf8_len((unsigned char)s[i]));
        i += ch.size();
        const int cw = d.textWidth(ch.c_str());
        if (width + cw > w) {
            lines.emplace_back();
            width = 0;
        }
        lines.back() += ch;
        width += cw;
    }
    const size_t from = lines.size() > max_lines ? lines.size() - max_lines : 0;
    for (size_t i = from; i < lines.size(); i++) d.drawString(lines[i].c_str(), x, y + (int)(i - from) * line_h);
}

void button(M5Canvas &d, const Rect &r, uint32_t color, const char *label) {
    d.fillRoundRect(r.x, r.y, r.w, r.h, 10, color);
    d.setTextColor(TEXT);
    d.setTextDatum(middle_center);
    d.drawString(label, r.x + r.w / 2, r.y + r.h / 2);
    d.setTextDatum(top_left);
}

// 画面全体を裏で描いてから 1 回で送る（ちらつき防止）
M5Canvas *canvas() {
    static M5Canvas *c = nullptr;
    if (!c) {
        c = new M5Canvas(&M5.Display);
        c->setPsram(true);
        c->setColorDepth(16);
        if (!c->createSprite(M5.Display.width(), M5.Display.height())) {
            delete c;
            c = nullptr;
        }
    }
    return c;
}

// ---------------------------------------------------------------- 画面の各部

void draw_header(M5Canvas &d, const std::string &voice) {
    d.fillRect(0, 0, d.width(), HEADER_H, HEADER);
    d.setTextColor(TEXT);
    d.drawString("Chibi-AI-VoiceChange", MARGIN, 18);
    button(d, VOICE_BUTTON, GRAY, ("声 " + voice).c_str());
    const int step = volume_step(app_state().volume);
    button(d, VOLUME_BUTTON, step ? 0x15803Du : GRAY, VOLUMES[step].label);
}

// 状態の文と、録音中の音量バー
void draw_message(M5Canvas &d, Phase ph, const std::string &message, bool error) {
    const int w = d.width() - 2 * TEXT_X;
    d.fillRoundRect(MARGIN, 64, d.width() - 2 * MARGIN, 52, 10, CARD);
    d.setTextColor(ph == Phase::FAILED || error ? ERR : ph == Phase::RECORDING ? REC : ph == Phase::IDLE ? OK : WARN);
    d.setClipRect(TEXT_X, 66, w, 30);
    d.drawString(message.c_str(), TEXT_X, 70);
    d.clearClipRect();
    const float level = ph == Phase::RECORDING ? rec_level_db() : -90.0f;
    d.fillRect(TEXT_X, 98, w, 10, 0x0B1220u);
    d.fillRect(TEXT_X, 98, std::clamp((int)((level + 70.0f) / 70.0f * w), 0, w), 10, level > -12.0f ? ERR : level > -30.0f ? OK : ACCENT);
}

// 認識文、読み、処理時間
void draw_turn(M5Canvas &d, const Turn &t) {
    const int w = d.width() - 2 * TEXT_X;
    d.fillRoundRect(MARGIN, 124, d.width() - 2 * MARGIN, 214, 10, CARD);
    d.setTextColor(TEXT);
    draw_wrapped(d, t.text, TEXT_X, 134, w, 27, 5);
    d.setTextColor(SUB);
    draw_wrapped(d, t.reading.empty() ? t.kana : t.reading, TEXT_X, 282, w, 25, 2);
    if (!t.id) return;
    char buf[128];
    std::snprintf(buf, sizeof(buf), "認識 %.1f秒  読み %.1f秒  声 %.1f秒", t.asr_ms / 1000, t.yomi_ms / 1000, t.tts_ms / 1000);
    d.setTextColor(WARN);
    d.drawString(buf, TEXT_X, 346);
}

void draw_main_button(M5Canvas &d, Phase ph) {
    const bool replay = can_replay();
    const Rect r = main_button(replay);
    char buf[64];
    switch (ph) {
        case Phase::IDLE:
            std::snprintf(buf, sizeof(buf), "● 話す（%d秒）", REC_SECONDS);
            button(d, r, ACCENT, buf);
            break;
        case Phase::RECORDING:
            std::snprintf(buf, sizeof(buf), "録音中  残り %d 秒", REC_SECONDS - std::min(rec_safe_samples() / REC_RATE, REC_SECONDS - 1));
            button(d, r, REC, buf);
            break;
        case Phase::SPEAKING: button(d, r, WARN, "■ 読み上げを止める"); break;
        case Phase::BOOT: button(d, r, GRAY, "起動中"); break;
        case Phase::FAILED: button(d, r, GRAY, "使えません"); break;
        default: button(d, r, GRAY, "処理中"); break;
    }
    if (replay) button(d, replay_button(), GRAY, "もう一度");
}

void ui_task(void *) {
    constexpr TickType_t LEVEL_PERIOD = pdMS_TO_TICKS(150);  // 録音中の音量バーと残り秒数
    auto &st = app_state();
    TickType_t last = 0;
    while (true) {
        const TickType_t now = xTaskGetTickCount();
        const bool tick = st.phase == Phase::RECORDING && now - last > LEVEL_PERIOD;
        if (tick) last = now;
        if (st.ui_dirty.exchange(false) || tick) draw_ui();
        vTaskDelay(pdMS_TO_TICKS(30));
    }
}

void next_voice() {
    auto &st = app_state();
    if (!st.tts) return;
    std::lock_guard<std::mutex> lk(st.mtx);
    st.voice = st.tts->next_voice(st.voice);
}

}  // namespace

bool ui_begin() { return create_lp_task(ui_task, "ui", 8192, 3, 1); }

void draw_ui() {
    M5Canvas *c = canvas();
    if (!c) return;
    M5Canvas &d = *c;
    auto &st = app_state();
    Turn turn;
    std::string message, voice;
    {
        std::lock_guard<std::mutex> lk(st.mtx);
        turn = st.turn;
        message = st.message;
        voice = st.voice;
    }
    const Phase ph = st.phase;
    d.fillScreen(BG);
    d.setFont(&FONT);
    d.setTextDatum(top_left);
    draw_header(d, voice);
    draw_message(d, ph, message, !turn.error.empty());
    draw_turn(d, turn);
    d.setTextColor(SUB);
    d.drawString(("LAN http://" + net_ip() + "/").c_str(), TEXT_X, 372);
    draw_main_button(d, ph);
    d.pushSprite(0, 0);
}

// 指で押しやすいよう、ボタンのまわりの余白も受け付ける
void handle_touch(int x, int y) {
    auto &st = app_state();
    if (y < HEADER_H) {
        if (x >= VOLUME_BUTTON.x - TOUCH_PAD) st.volume = VOLUMES[(volume_step(st.volume) + 1) % VOLUME_STEPS].value;
        else if (x >= VOICE_BUTTON.x - TOUCH_PAD) next_voice();
    } else if (y >= main_button(false).y - TOUCH_PAD) {
        if (can_replay() && x >= replay_button().x - TOUCH_PAD) {
            Job job;
            job.source = Source::REPLAY;
            submit(job);
        } else if (st.phase == Phase::IDLE) {
            start_recording();
        } else if (st.phase == Phase::SPEAKING) {
            play_abort();
        }
    }
    st.ui_dirty = true;
}

}  // namespace corep4x
