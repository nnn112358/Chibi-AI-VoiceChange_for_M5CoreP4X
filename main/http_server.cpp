// Chibi-AI-VoiceChange for M5Stack CoreP4X (ESP32-P4)
// Author: @nnn112358 (https://github.com/nnn112358)
// SPDX-License-Identifier: Apache-2.0
#include "http_server.h"

#include "app_state.h"
#include "audio.h"
#include "logbuf.h"
#include "talk.h"
#include "wav.h"

#include <esp_app_desc.h>
#include <esp_heap_caps.h>
#include <esp_http_server.h>
#include <esp_log.h>
#include <esp_system.h>
#include <esp_timer.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace corep4x {

namespace {

const char *TAG = "http";
constexpr size_t TEXT_MAX = 2048, WAV_MAX = (size_t)REC_CAP * 2 + 4096, SEND_CHUNK = 8192;

// ---------------------------------------------------------------- JSON

std::string json_str(const std::string &s) {
    std::string o = "\"";
    for (const char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += c; }
        else if (c == '\n') o += "\\n";
        else if ((unsigned char)c < 0x20) { char b[8]; std::snprintf(b, sizeof(b), "\\u%04x", c); o += b; }
        else o += c;
    }
    return o + "\"";
}

std::string turn_json(const Turn &t) {
    char num[200];
    std::snprintf(num, sizeof(num),
                  ",\"rec_s\":%.2f,\"asr_s\":%.2f,\"asr_ms\":%.0f,\"yomi_ms\":%.0f,\"tts_ms\":%.0f,\"tts_s\":%.2f,\"wait_ms\":%.0f}",
                  t.rec_s, t.asr_s, t.asr_ms, t.yomi_ms, t.tts_ms, t.tts_s, t.wait_ms);
    return "{\"id\":" + std::to_string(t.id) + ",\"text\":" + json_str(t.text) + ",\"kana\":" + json_str(t.kana) +
           ",\"reading\":" + json_str(t.reading) + ",\"error\":" + json_str(t.error) + num;
}

std::string memory_json() {
    char b[200];
    std::snprintf(b, sizeof(b),
                  "{\"free_int\":%u,\"largest_int\":%u,\"min_int\":%u,\"free_psram\":%u,\"largest_psram\":%u,\"min_psram\":%u}",
                  (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                  (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                  (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
                  (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
                  (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM),
                  (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM));
    return b;
}

std::string status_json() {
    auto &st = app_state();
    Turn turn;
    std::string message, voice, voices;
    {
        std::lock_guard<std::mutex> lk(st.mtx);
        turn = st.turn;
        message = st.message;
        voice = st.voice;
    }
    if (st.tts) for (const auto &v : st.tts->voices()) voices += (voices.empty() ? "" : ",") + json_str(v);
    char num[160];
    std::snprintf(num, sizeof(num), ",\"volume\":%d,\"turns\":%d,\"errors\":%d,\"uptime_s\":%.0f,\"reset_reason\":%d",
                  st.volume.load(), st.turns.load(), st.errors.load(), esp_timer_get_time() / 1e6, (int)esp_reset_reason());
    return std::string("{\"phase\":\"") + phase_name(st.phase) + "\",\"message\":" + json_str(message) +
           ",\"build\":" + json_str(std::string(esp_app_get_description()->version) + " " + esp_app_get_elf_sha256_str()) +
           ",\"voice\":" + json_str(voice) + ",\"voices\":[" + voices + "],\"level_db\":" + std::to_string((int)rec_level_db()) +
           ",\"turn\":" + turn_json(turn) + num + ",\"mem\":" + memory_json() + "}\n";
}

// ---------------------------------------------------------------- 送受信の部品

esp_err_t send(httpd_req_t *req, const std::string &body, const char *type) {
    httpd_resp_set_type(req, type);
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, body.data(), body.size());
}

esp_err_t send_status(httpd_req_t *req) { return send(req, status_json(), "application/json; charset=utf-8"); }

esp_err_t send_busy(httpd_req_t *req) {
    httpd_resp_set_status(req, "409 Conflict");
    return send(req, std::string("{\"error\":\"busy\",\"phase\":\"") + phase_name(app_state().phase) + "\"}\n", "application/json");
}

esp_err_t send_wav(httpd_req_t *req, const int16_t *pcm, int n, int rate) {
    httpd_resp_set_type(req, "audio/wav");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    const WavHeader h(n, rate);
    if (httpd_resp_send_chunk(req, reinterpret_cast<const char *>(&h), sizeof(h)) != ESP_OK) return ESP_FAIL;
    const char *p = reinterpret_cast<const char *>(pcm);
    for (size_t off = 0, total = (size_t)n * 2; off < total; off += SEND_CHUNK)
        if (httpd_resp_send_chunk(req, p + off, std::min(SEND_CHUNK, total - off)) != ESP_OK) return ESP_FAIL;
    return httpd_resp_send_chunk(req, nullptr, 0);
}

std::string query(httpd_req_t *req, const char *key, const char *def) {
    char q[96], v[32];
    if (httpd_req_get_url_query_str(req, q, sizeof(q)) != ESP_OK) return def;
    return httpd_query_key_value(q, key, v, sizeof(v)) == ESP_OK ? v : def;
}

bool receive(httpd_req_t *req, size_t max, std::string &body) {
    if (req->content_len == 0 || req->content_len > max) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "body size");
        return false;
    }
    body.resize(req->content_len);
    int timeouts = 0;
    for (size_t got = 0; got < body.size();) {
        const int r = httpd_req_recv(req, &body[got], body.size() - got);
        if (r == HTTPD_SOCK_ERR_TIMEOUT && ++timeouts < 3) continue;
        if (r <= 0) return false;
        got += (size_t)r;
    }
    return true;
}

// start(done) で処理を始め、終わるまで待って結果を返す。サーバは 1 本のタスクで動くので、待つ間はほかの要求
// （/stop など）を受けられない。wait が false ならすぐ応答し、結果は /status で見る
template <class Start>
esp_err_t run_and_reply(httpd_req_t *req, bool wait, Start start) {
    SemaphoreHandle_t done = wait ? xSemaphoreCreateBinary() : nullptr;
    const bool ok = start(done);
    if (ok && done) xSemaphoreTake(done, portMAX_DELAY);
    if (done) vSemaphoreDelete(done);
    return ok ? send_status(req) : send_busy(req);
}

// ---------------------------------------------------------------- 各パスの処理

extern const char index_start[] asm("_binary_index_html_start");

esp_err_t get_index(httpd_req_t *req) {
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req, index_start, HTTPD_RESP_USE_STRLEN);
}
esp_err_t get_log(httpd_req_t *req) { return send(req, logbuf_text(), "text/plain; charset=utf-8"); }
esp_err_t get_rec_wav(httpd_req_t *req) { return send_wav(req, rec_buffer(), rec_safe_samples(), REC_RATE); }
esp_err_t get_tts_wav(httpd_req_t *req) { return send_wav(req, voice_buffer(), voice_samples(), VOICE_RATE); }

esp_err_t post_start(httpd_req_t *req) { return run_and_reply(req, false, start_recording); }
esp_err_t post_record(httpd_req_t *req) { return run_and_reply(req, true, start_recording); }

esp_err_t post_stop(httpd_req_t *req) {
    if (app_state().phase != Phase::SPEAKING) return send_busy(req);
    play_abort();
    return send_status(req);
}

esp_err_t wav_job(httpd_req_t *req, Goal goal) {
    std::string body;
    if (!receive(req, WAV_MAX, body)) return ESP_FAIL;
    size_t offset = 0;
    int samples = 0;
    if (!find_pcm(body, REC_RATE, offset, samples) || samples > REC_CAP)
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "need a 16 kHz mono 16-bit PCM WAV of 20 s or less");
    Job job;
    job.source = query(req, "agc", "0") == "1" ? Source::MIC : Source::WAV;
    job.goal = goal;
    job.play = query(req, "play", "1") == "1";
    return run_and_reply(req, query(req, "wait", "1") != "0", [&](SemaphoreHandle_t done) {
        job.done = done;
        const bool ok = submit(job, reinterpret_cast<const int16_t *>(body.data() + offset), samples);
        std::string().swap(body);  // 推論の間は PSRAM を空ける
        return ok;
    });
}
esp_err_t post_asr(httpd_req_t *req) { return wav_job(req, Goal::TEXT); }
esp_err_t post_talk(httpd_req_t *req) { return wav_job(req, Goal::VOICE); }

esp_err_t text_job(httpd_req_t *req, Goal goal) {
    Job job;
    if (!receive(req, TEXT_MAX, job.text)) return ESP_FAIL;
    job.source = Source::TEXT;
    job.goal = goal;
    job.play = query(req, "play", "1") == "1";
    return run_and_reply(req, query(req, "wait", "1") != "0", [&](SemaphoreHandle_t done) {
        job.done = done;
        return submit(job);
    });
}
esp_err_t post_say(httpd_req_t *req) { return text_job(req, Goal::VOICE); }
esp_err_t post_read(httpd_req_t *req) { return text_job(req, Goal::READING); }

esp_err_t post_set(httpd_req_t *req) {
    auto &st = app_state();
    const std::string voice = query(req, "voice", ""), volume = query(req, "volume", "");
    if (!voice.empty()) {
        if (!st.tts->has_voice(voice)) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "unknown voice");
        std::lock_guard<std::mutex> lk(st.mtx);
        st.voice = voice;
    }
    if (!volume.empty()) st.volume = std::clamp(std::atoi(volume.c_str()), 0, 255);
    st.ui_dirty = true;
    return send_status(req);
}

// 起動に失敗したときは、先頭の 3 つ（状態とログ）だけを登録する
constexpr int ROUTES_WHEN_FAILED = 3;
const httpd_uri_t ROUTES[] = {
    {"/", HTTP_GET, get_index, nullptr},
    {"/status", HTTP_GET, send_status, nullptr},
    {"/log", HTTP_GET, get_log, nullptr},
    {"/rec.wav", HTTP_GET, get_rec_wav, nullptr},
    {"/tts.wav", HTTP_GET, get_tts_wav, nullptr},
    {"/start", HTTP_POST, post_start, nullptr},
    {"/stop", HTTP_POST, post_stop, nullptr},
    {"/record", HTTP_POST, post_record, nullptr},
    {"/asr", HTTP_POST, post_asr, nullptr},
    {"/talk", HTTP_POST, post_talk, nullptr},
    {"/say", HTTP_POST, post_say, nullptr},
    {"/read", HTTP_POST, post_read, nullptr},
    {"/set", HTTP_POST, post_set, nullptr},
};

}  // namespace

void http_begin() {
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.stack_size = 8192;
    cfg.core_id = 1;
    cfg.max_uri_handlers = std::size(ROUTES);
    cfg.recv_wait_timeout = 10;
    cfg.send_wait_timeout = 10;
    cfg.lru_purge_enable = true;
    httpd_handle_t srv = nullptr;
    if (httpd_start(&srv, &cfg) != ESP_OK) {
        ESP_LOGE(TAG, "HTTP server failed to start");
        return;
    }
    const int n = app_state().ready ? (int)std::size(ROUTES) : ROUTES_WHEN_FAILED;
    for (int i = 0; i < n; i++) ESP_ERROR_CHECK(httpd_register_uri_handler(srv, &ROUTES[i]));
}

}  // namespace corep4x
