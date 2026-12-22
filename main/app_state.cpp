// Chibi-AI-VoiceChange for M5Stack CoreP4X (ESP32-P4)
// Author: @nnn112358 (https://github.com/nnn112358)
// SPDX-License-Identifier: Apache-2.0
#include "app_state.h"

namespace corep4x {

AppState &app_state() {
    static AppState st;
    return st;
}

const char *phase_name(Phase p) {
    static const char *const names[] = {"boot", "idle", "recording", "recognizing", "reading", "synthesizing", "speaking", "failed"};
    return names[(int)p];
}

void set_phase(Phase p, const std::string &message) {
    auto &st = app_state();
    {
        std::lock_guard<std::mutex> lk(st.mtx);
        st.message = message;
    }
    st.phase = p;
    st.ui_dirty = true;
}

Turn copy_turn() {
    auto &st = app_state();
    std::lock_guard<std::mutex> lk(st.mtx);
    return st.turn;
}

}  // namespace corep4x
