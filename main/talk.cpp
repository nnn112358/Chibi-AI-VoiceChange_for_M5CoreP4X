// Chibi-AI-VoiceChange for M5Stack CoreP4X (ESP32-P4)
// Author: @nnn112358 (https://github.com/nnn112358)
// SPDX-License-Identifier: Apache-2.0
#include "talk.h"

#include "app_state.h"
#include "audio.h"
#include "board_memory.h"
#include "pcm.h"

#include "chibi/kernels.h"

#include <esp_log.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include <algorithm>
#include <cmath>
#include <new>
#include <vector>

namespace corep4x {

namespace {

const char *TAG = "talk";
QueueHandle_t g_jobs = nullptr;
SemaphoreHandle_t g_rec_done = nullptr;
std::mutex g_gate;              // phase を見てから変えるまでを 1 つにまとめる
std::atomic<int> g_rec_gen{0};  // 録音ごとに +1（字幕の状態を捨てる合図）

// ---------------------------------------------------------------- 録音中の字幕

// 新しい音声だけを逐次エンコーダに流す
struct Live {
    chibi_asr::StreamPtr state;
    int gen = -1, fed = 0, peak = 0;
    std::vector<int16_t> scratch;
};

void feed_live(Live &live) {
    auto &st = app_state();
    if (st.phase != Phase::RECORDING) return;
    if (live.gen != g_rec_gen || !live.state) {
        live.state = st.asr->stream_create();
        live.gen = g_rec_gen;
        live.fed = live.peak = 0;
    }
    const int safe = rec_safe_samples(), n = safe - live.fed;
    if (n < REC_CHUNK) return;
    const int16_t *src = rec_buffer() + live.fed;
    live.peak = std::max(live.peak, peak_of(src, n));
    scale_pcm(src, n, peak_gain(live.peak), live.scratch);
    live.fed = safe;
    chibi_asr::Streamed out;
    if (st.asr->stream_push_i16(*live.state, live.scratch.data(), n, &out) && st.phase == Phase::RECORDING) {
        std::lock_guard<std::mutex> lk(st.mtx);
        st.turn.text = out.ctc;
        st.turn.kana = out.kana;
        st.ui_dirty = true;
    }
}

// ---------------------------------------------------------------- 文字起こし

void recognize(const int16_t *pcm, int n, bool level, Turn &turn) {
    const int peak = peak_of(pcm, n);
    const float gain = level ? peak_gain(peak) : 1.0f;
    std::vector<int16_t> scaled;
    scale_pcm(pcm, n, gain, scaled);
    chibi_asr::Timings t;
    const auto r = app_state().asr->recognize_i16(scaled.data(), n, &t);
    turn.asr_s = (double)n / REC_RATE;
    turn.asr_ms = t.total_ms();
    turn.text = r.text;
    turn.kana = r.kana;
    ESP_LOGI(TAG, "asr %.2fs peak=%d gain=%.1f: fbank=%.0f sub=%.0f enc=%.0f ctc=%.0f ms: %s", turn.asr_s, peak, gain,
             t.fbank_ms, t.subsample_ms, t.encoder_ms, t.ctc_ms, r.text.c_str());
}

// rec_buffer の音声を turn.text にする。声がなければ turn.error を書く
void transcribe(const Job &job, Turn &turn) {
    int from = 0, to = rec_safe_samples();
    turn.rec_s = (double)to / REC_RATE;
    if (job.source == Source::MIC) {
        const VoiceRange v = find_voice(rec_buffer(), to);
        ESP_LOGI(TAG, "voice: %d loud chunks, %.1f-%.1f s", v.loud_chunks, (double)v.from / REC_RATE, (double)v.to / REC_RATE);
        if (!v.found) {
            turn.error = "声が聞こえませんでした";
            return;
        }
        from = v.from;
        to = v.to;
    }
    set_phase(Phase::RECOGNIZING, "文字起こししています");
    recognize(rec_buffer() + from, to - from, job.source == Source::MIC, turn);
    if (turn.text.empty()) turn.error = "聞き取れませんでした";
}

// ---------------------------------------------------------------- 読み上げ

// voice_buffer に書けた分から鳴らす。途中で例外が出ても、マイクに戻してから抜ける
class Playback {
public:
    ~Playback() {
        if (!active_) return;
        play_abort();
        play_end();
    }
    bool active() const { return active_; }
    bool stopped() const { return active_ && play_aborted(); }
    void begin() {
        play_begin();
        active_ = true;
    }
    void finish() {
        if (active_) play_end();
        active_ = false;
    }

private:
    bool active_ = false;
};

// chibi-asr の「語彙にない文字」は読めないので取り除く
std::string without_unknown(std::string s) {
    static const std::string UNKNOWN = "□";
    for (size_t at = 0; (at = s.find(UNKNOWN, at)) != std::string::npos;) s.erase(at, UNKNOWN.size());
    return s;
}

// 1 文を読み、goal が VOICE なら voice_buffer の end から書いて end を進める。書ききれなければ false
bool voice_sentence(const std::u32string &sentence, const Job &job, const chibi::Options &opt, bool playing, int &end,
                    chibi::Timings &t, Turn &turn) {
    auto &st = app_state();
    std::u32string reading;
    const auto layer1 = st.tts->read(sentence, &reading, &t, true);
    turn.reading += chibi::encode(reading) + " ";
    {
        std::lock_guard<std::mutex> lk(st.mtx);
        st.turn.reading = turn.reading;
    }
    if (job.goal != Goal::VOICE) return true;
    if (!playing) set_phase(Phase::SYNTHESIZING, "声を作っています");
    int at = end;
    bool full = false;
    st.tts->synthesize(layer1, opt, [&](const float *x, int n) {
        int16_t *out = voice_buffer();
        for (int i = 0; i < n; i++) {
            if (at >= VOICE_CAP) { full = true; return; }
            out[at++] = (int16_t)std::lrintf(std::clamp(x[i], -1.0f, 1.0f) * 32767.0f);
        }
    }, &t);
    end = at;
    return !full;
}

// 1 文ずつ合成し、できたものから鳴らす
void speak(const Job &job, Turn &turn) {
    auto &st = app_state();
    chibi::Options opt;
    {
        std::lock_guard<std::mutex> lk(st.mtx);
        opt.voice = st.voice;
    }
    opt.fast_mode = true;
    chibi::Timings t;
    voice_samples() = 0;
    Playback playback;
    int end = 0;
    bool room = true;
    auto rest = chibi::sentences(chibi::finished(chibi::decode(without_unknown(turn.text))));
    std::reverse(rest.begin(), rest.end());  // 後ろから取り出す
    while (!rest.empty() && room && !playback.stopped()) {
        const std::u32string sentence = rest.back();
        rest.pop_back();
        const int from = end;
        const size_t reading_size = turn.reading.size();
        // 長すぎるか、メモリが足りなければ、短く分けてやり直す
        auto split = [&] {
            const auto parts = chibi::shorter(sentence);
            if (parts.empty()) return false;
            rest.insert(rest.end(), parts.rbegin(), parts.rend());
            turn.reading.resize(reading_size);
            return true;
        };
        try {
            room = voice_sentence(sentence, job, opt, playback.active(), end, t, turn);
        } catch (const chibi::NothingToRead &) {
            continue;
        } catch (const chibi::TooLong &) {
            if (!split()) throw;
            continue;
        } catch (const std::bad_alloc &) {
            ESP_LOGW(TAG, "out of memory, splitting a sentence of %u characters", (unsigned)sentence.size());
            if (!split()) throw;
            continue;
        }
        if (end == from) continue;
        opt.seed++;
        voice_samples() = end;
        if (!job.play) continue;
        if (!playback.active()) {
            playback.begin();
            turn.wait_ms = (chibi::now_us() - job.t_submit) / 1000.0;
            set_phase(Phase::SPEAKING, "読み上げています");
        }
        play_push(from, end - from);
    }
    if (!room) ESP_LOGW(TAG, "voice buffer full");
    playback.finish();
    if (turn.reading.empty()) turn.error = "読み上げる文字がありません";
    turn.yomi_ms = t.yomi_ms();
    turn.tts_ms = t.voice_ms();
    turn.tts_s = (double)end / VOICE_RATE;
    ESP_LOGI(TAG, "tts %.2fs voice=%s yomi=%.0f voice=%.0f ms wait=%.0f ms: %s", turn.tts_s, opt.voice.c_str(),
             turn.yomi_ms, turn.tts_ms, turn.wait_ms, turn.reading.c_str());
}

void replay() {
    play_begin();
    set_phase(Phase::SPEAKING, "もう一度読み上げています");
    play_push(0, voice_samples());
    play_end();
}

// ---------------------------------------------------------------- ワーカー

void publish(const Turn &turn) {
    auto &st = app_state();
    std::lock_guard<std::mutex> lk(st.mtx);
    st.turn = turn;
}

void run(const Job &job) {
    auto &st = app_state();
    if (job.source == Source::REPLAY) return replay();
    Turn turn;
    turn.id = ++st.turns;
    try {
        if (job.source == Source::TEXT) turn.text = job.text;
        else transcribe(job, turn);
        publish(turn);
        if (turn.error.empty() && job.goal != Goal::TEXT) {
            set_phase(Phase::READING, "読みとアクセントを調べています");
            speak(job, turn);
        }
    } catch (const std::exception &e) {
        turn.error = e.what();
        st.errors++;
        ESP_LOGE(TAG, "turn %d: %s", turn.id, e.what());
    }
    publish(turn);
}

void worker(void *) {
    Live live;
    while (true) {
        Job *raw = nullptr;
        if (xQueueReceive(g_jobs, &raw, pdMS_TO_TICKS(20)) == pdTRUE) {
            const std::unique_ptr<Job> job(raw);
            live.state.reset();
            run(*job);
            const std::string err = copy_turn().error;
            set_phase(Phase::IDLE, err.empty() ? "待機中" : err);
            log_heap("turn done");
            if (job->done) xSemaphoreGive(job->done);
            continue;
        }
        try {
            feed_live(live);
        } catch (const std::exception &e) {
            ESP_LOGE(TAG, "live: %s", e.what());
            live.state.reset();
            vTaskDelay(pdMS_TO_TICKS(500));
        }
    }
}

void enqueue(const Job &job) {
    Job *p = new Job(job);
    if (p->t_submit == 0) p->t_submit = chibi::now_us();
    xQueueSend(g_jobs, &p, portMAX_DELAY);
}

}  // namespace

bool talk_begin() {
    g_jobs = xQueueCreate(4, sizeof(Job *));
    // PIE は LP RAM に書けないので、スタックは静的に置く（chibi_worker と同じ理由）
    constexpr size_t STACK = 32768;
    alignas(16) static StackType_t stack[STACK];
    static StaticTask_t tcb;
    return xTaskCreateStaticPinnedToCore(worker, "talk", STACK, nullptr, 5, stack, &tcb, 0) != nullptr;
}

bool submit(const Job &job, const int16_t *pcm, int samples) {
    std::lock_guard<std::mutex> lk(g_gate);
    if (app_state().phase != Phase::IDLE) return false;
    if (pcm) rec_load(pcm, samples);
    const bool audio = job.source == Source::WAV || job.source == Source::MIC;
    set_phase(audio ? Phase::RECOGNIZING : Phase::READING, "処理しています");
    enqueue(job);
    return true;
}

bool start_recording(SemaphoreHandle_t done) {
    std::lock_guard<std::mutex> lk(g_gate);
    if (app_state().phase != Phase::IDLE) return false;
    publish(Turn{});
    g_rec_done = done;
    rec_start();
    g_rec_gen++;
    set_phase(Phase::RECORDING, "話してください");
    return true;
}

void finish_recording() {
    std::lock_guard<std::mutex> lk(g_gate);
    if (app_state().phase != Phase::RECORDING) return;
    Job job;
    job.source = Source::MIC;
    job.t_submit = chibi::now_us();
    job.done = g_rec_done;
    rec_stop();
    set_phase(Phase::RECOGNIZING, "文字起こししています");
    enqueue(job);
}

}  // namespace corep4x
