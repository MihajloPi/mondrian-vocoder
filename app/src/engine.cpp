#include "engine.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>

#include "miniaudio.h"
#include "ptt.h"
#include "ring.h"
extern "C" {
#include "chansim.h"
}

using clk = std::chrono::steady_clock;
using namespace std::chrono_literals;

namespace {

constexpr int SPEECH_RATE = MONDRIAN_SPEECH_RATE;   // 16 kHz: microphone, speaker
constexpr int MODEM_RATE = MONDRIAN_MODEM_RATE;     // 8 kHz: the radio
constexpr int RX_CHUNK = 960;                       // radio samples per mondrian_rx call
constexpr int SOURCE_MAX = SPEECH_RATE;             // at most 1 s of speech per step
constexpr float SIM_REF_RMS = 0.354f;               // rms of the transmitter's own output
constexpr int FFT_N = 512;

float db_to_lin(float db) { return std::pow(10.0f, db / 20.0f); }

float peak_of(const float *x, int n) {
    float p = 0;
    for (int i = 0; i < n; i++) p = std::max(p, std::fabs(x[i]));
    return p;
}

// A sound device and the queue between it and the worker.
struct Stream {
    ma_device dev{};
    bool open = false;
    std::unique_ptr<Ring> ring;
    std::atomic<float> gain{1.0f};        // playback: applied in the callback
    size_t prebuffer = 0;                 // playback: samples queued before it starts after running dry
    std::atomic<bool> flush{false};       // playback: play what is there even if below prebuffer
    bool playing = false;                 // playback: callback only
    std::atomic<long> dropped{0};
};

void capture_cb(ma_device *d, void *, const void *in, ma_uint32 n) {
    auto *s = static_cast<Stream *>(d->pUserData);
    size_t k = s->ring->push(static_cast<const float *>(in), n);
    if (k < n) s->dropped += (long)(n - k);
}

void playback_cb(ma_device *d, void *out, const void *, ma_uint32 n) {
    auto *s = static_cast<Stream *>(d->pUserData);
    float *o = static_cast<float *>(out);
    size_t k = 0;
    if (!s->playing && (s->ring->size() >= s->prebuffer || (s->flush && s->ring->size() > 0))) s->playing = true;
    if (s->playing) {
        k = s->ring->pop(o, n);
        if (k < n) s->playing = false;    // ran dry: build up a cushion again before the next burst
    }
    float g = s->gain.load(std::memory_order_relaxed);
    for (size_t i = 0; i < k; i++) o[i] *= g;
    for (size_t i = k; i < n; i++) o[i] = 0;
}

// Radix-2 complex FFT, in place, for the spectrum display.
void fft(float *re, float *im, int n) {
    for (int i = 1, j = 0; i < n; i++) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { std::swap(re[i], re[j]); std::swap(im[i], im[j]); }
    }
    for (int len = 2; len <= n; len <<= 1) {
        double a = -2 * 3.14159265358979323846 / len;
        float wr = (float)std::cos(a), wi = (float)std::sin(a);
        for (int i = 0; i < n; i += len) {
            float cr = 1, ci = 0;
            for (int k = 0; k < len / 2; k++) {
                int p = i + k, q = p + len / 2;
                float tr = re[q] * cr - im[q] * ci, ti = re[q] * ci + im[q] * cr;
                re[q] = re[p] - tr; im[q] = im[p] - ti;
                re[p] += tr; im[p] += ti;
                float t = cr * wr - ci * wi; ci = cr * wi + ci * wr; cr = t;
            }
        }
    }
}

std::string clock_text(std::time_t t, const char *fmt) {
    char b[64];
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    std::strftime(b, sizeof b, fmt, &tm);
    return b;
}

}  // namespace

struct Engine::Impl {
    // ---- owned by the UI thread
    ma_context ctx{};
    bool ctx_ok = false;
    std::vector<ma_device_info> capture_info, playback_info;
    EngineConfig cfg;
    Stream mic, spk, rin, rout;
    std::thread worker;
    std::atomic<bool> quit{false};
    bool running = false;

    // ---- the codec: the worker holds `lib` while it works, the UI only briefly
    std::mutex lib;
    mondrian_t *m = nullptr;
    SerialPtt ptt;
    PttLine line = PttLine::None;
    chansim_t *ch = nullptr;
    ma_decoder dec{};
    bool dec_ok = false;

    // ---- live controls
    std::atomic<bool> ptt_req{false};
    std::atomic<float> mic_gain{1}, tx_level{0.5f}, rx_volume{1};
    std::atomic<int> tot_s{180};
    std::atomic<float> sim_snr{10}, sim_dop{0}, sim_dly{0}, sim_off{0};
    std::mutex station_mx;
    std::string call, grid;

    // ---- recording
    std::mutex rec_mx;
    ma_encoder enc{};
    bool rec_ok = false;
    std::string rec_file;

    // ---- worker state
    TxState state = TxState::Receive;
    clk::time_point tx_start, empty_since, pace_t0;
    bool empty_seen = false, tot_latch = false, was_sync = false;
    double paced_given = 0, sim_carry = 0;
    long rx_fed = 0;
    float pk_mic = 0, pk_rin = 0, pk_rout = 0, pk_spk = 0;
    clk::time_point clip_in_at{}, clip_out_at{};
    double busy_s = 0, audio_s = 0;
    float load = 0;
    std::vector<float> src, modem, speech, radio, rec16;
    float spec_buf[FFT_N]{};
    int spec_fill = 0;
    float hann[FFT_N];

    // ---- shared with the UI
    std::mutex out_mx;
    Snapshot snap;
    std::vector<float> spec_rows;
    std::vector<HeardStation> heard;
    std::deque<std::string> log;

    explicit Impl(bool null_audio) {
        ma_backend null_backend = ma_backend_null;
        ctx_ok = ma_context_init(null_audio ? &null_backend : nullptr, null_audio ? 1 : 0, nullptr, &ctx) == MA_SUCCESS;
        for (int i = 0; i < FFT_N; i++) hann[i] = 0.5f - 0.5f * (float)std::cos(2 * 3.14159265358979323846 * i / FFT_N);
        src.resize(SOURCE_MAX);
        modem.resize(SOURCE_MAX / 2 + 4096);
        speech.resize(MONDRIAN_RX_MAX_OUT(RX_CHUNK));
        radio.resize(RX_CHUNK);
    }

    void note(const std::string &s) {
        std::lock_guard<std::mutex> g(out_mx);
        log.push_back(clock_text(std::time(nullptr), "%H:%M:%S  ") + s);
        while (log.size() > 500) log.pop_front();
    }

    // ------------------------------------------------------------ devices
    void enumerate() {
        capture_info.clear(); playback_info.clear();
        if (!ctx_ok) return;
        ma_device_info *pi = nullptr, *ci = nullptr;
        ma_uint32 np = 0, nc = 0;
        if (ma_context_get_devices(&ctx, &pi, &np, &ci, &nc) != MA_SUCCESS) return;
        playback_info.assign(pi, pi + np);
        capture_info.assign(ci, ci + nc);
    }

    const ma_device_id *find(ma_device_type type, const std::string &name) {
        if (name.empty()) return nullptr;
        if (capture_info.empty() && playback_info.empty()) enumerate();
        auto &list = type == ma_device_type_capture ? capture_info : playback_info;
        for (auto &d : list)
            if (name == d.name) return &d.id;
        note("Device \"" + name + "\" not found, using the system default");
        return nullptr;
    }

    bool open_device(Stream &s, ma_device_type type, const std::string &name, int rate, size_t ring_size,
                     const char *what, std::string &err) {
        s.ring = std::make_unique<Ring>(ring_size);
        s.playing = false; s.flush = false; s.dropped = 0;
        ma_device_config c = ma_device_config_init(type);
        if (type == ma_device_type_capture) {
            c.capture.pDeviceID = find(type, name);
            c.capture.format = ma_format_f32;
            c.capture.channels = 1;
            c.dataCallback = capture_cb;
        } else {
            c.playback.pDeviceID = find(type, name);
            c.playback.format = ma_format_f32;
            c.playback.channels = 1;
            c.dataCallback = playback_cb;
        }
        c.sampleRate = (ma_uint32)rate;
        c.pUserData = &s;
        c.periodSizeInMilliseconds = 10;
        c.resampling.linear.lpfOrder = MA_MAX_FILTER_ORDER;
        if (ma_device_init(&ctx, &c, &s.dev) != MA_SUCCESS) {
            err += std::string("Cannot open the ") + what + ". ";
            note(std::string("Cannot open the ") + what);
            return false;
        }
        s.open = true;
        note(std::string(what) + ": " + s.dev.playback.name + s.dev.capture.name);
        return true;
    }

    void close_device(Stream &s) {
        if (s.open) ma_device_uninit(&s.dev);
        s.open = false;
    }

    void key(bool on) {
        if (line != PttLine::None && ptt.is_open() && !ptt.key(line, on)) note("PTT: the serial port did not respond");
    }

    // --------------------------------------------------------------- worker
    void run() {
        pace_t0 = clk::now();
        paced_given = 0;
        while (!quit.load()) {
            std::this_thread::sleep_for(5ms);
            std::lock_guard<std::mutex> g(lib);
            step();
        }
        std::lock_guard<std::mutex> g(lib);
        if (state != TxState::Receive) key(false);
        state = TxState::Receive;
    }

    // Speech in, 16 kHz, with the gain applied. Also the clock of the
    // simulator: the microphone sets the pace, or the wall clock for a file.
    int pull_source(float *x, int max) {
        int n;
        auto paced = [&]() {
            double due = std::chrono::duration<double>(clk::now() - pace_t0).count() * SPEECH_RATE - paced_given;
            int k = (int)std::min<double>(std::max(due, 0.0), max);
            paced_given += k;
            return k;
        };
        if (cfg.source_file && dec_ok) {
            n = paced();
            if (state == TxState::Transmit) {
                ma_uint64 got = 0, total = 0;
                while (total < (ma_uint64)n) {
                    ma_decoder_read_pcm_frames(&dec, x + total, (ma_uint64)n - total, &got);
                    if (got == 0) { ma_decoder_seek_to_pcm_frame(&dec, 0); ma_decoder_read_pcm_frames(&dec, x + total, (ma_uint64)n - total, &got); }
                    if (got == 0) break;
                    total += got;
                }
                std::fill(x + total, x + n, 0.0f);
            } else std::fill(x, x + n, 0.0f);
        } else if (mic.open) {
            n = (int)mic.ring->pop(x, (size_t)max);
        } else {
            n = paced();
            std::fill(x, x + n, 0.0f);
        }
        float g = mic_gain.load();
        for (int i = 0; i < n; i++) x[i] *= g;
        pk_mic = std::max(pk_mic, peak_of(x, n));
        return n;
    }

    void spectrum(const float *x, int n) {
        for (int i = 0; i < n; i++) {
            spec_buf[spec_fill++] = x[i];
            if (spec_fill < FFT_N) continue;
            float re[FFT_N], im[FFT_N];
            for (int k = 0; k < FFT_N; k++) { re[k] = spec_buf[k] * hann[k]; im[k] = 0; }
            fft(re, im, FFT_N);
            float row[SPECTRUM_BINS];
            for (int k = 0; k < SPECTRUM_BINS; k++)
                row[k] = 10.0f * std::log10((re[k] * re[k] + im[k] * im[k]) / (FFT_N * FFT_N / 16.0f) + 1e-12f);
            {
                std::lock_guard<std::mutex> g(out_mx);
                spec_rows.insert(spec_rows.end(), row, row + SPECTRUM_BINS);
                if (spec_rows.size() > (size_t)SPECTRUM_BINS * 256)
                    spec_rows.erase(spec_rows.begin(), spec_rows.end() - (size_t)SPECTRUM_BINS * 256);
            }
            std::memmove(spec_buf, spec_buf + FFT_N / 2, sizeof(float) * FFT_N / 2);   // half overlap: 32 ms rows
            spec_fill = FFT_N / 2;
        }
    }

    void record(const float *x, int n) {
        std::lock_guard<std::mutex> g(rec_mx);
        if (!rec_ok) return;
        rec16.resize((size_t)n * 2);
        auto *s = reinterpret_cast<int16_t *>(rec16.data());
        for (int i = 0; i < n; i++) s[i] = (int16_t)std::lrint(std::clamp(x[i], -1.0f, 1.0f) * 32767.0f);
        ma_encoder_write_pcm_frames(&enc, s, (ma_uint64)n, nullptr);
    }

    // Radio audio (8 kHz) into the receiver, speech out to the speaker.
    void receive(const float *x, int n) {
        for (int i = 0; i < n; i += RX_CHUNK) {
            int k = std::min(RX_CHUNK, n - i);
            int out = mondrian_rx(m, x + i, k, speech.data());
            rx_fed += k;
            if (out > 0) {
                if (spk.open) spk.dropped += (long)(out - (int)spk.ring->push(speech.data(), (size_t)out));
                pk_spk = std::max(pk_spk, peak_of(speech.data(), out) * spk.gain.load());
                record(speech.data(), out);
            }
        }
        audio_s += (double)n / MODEM_RATE;
        float p = peak_of(x, n);
        pk_rin = std::max(pk_rin, p);
        if (p >= 0.99f && cfg.mode == Mode::Radio) clip_in_at = clk::now();   // the simulator has no converter to clip
        spectrum(x, n);
        // Sample positions are a `long`, 32 bits on Windows: start afresh
        // after a day or so without a signal, long before they could run out.
        mondrian_status_t st;
        mondrian_rx_status(m, &st);
        if (!st.sync && rx_fed > 600000000L) { mondrian_rx_reset(m); rx_fed = 0; }
    }

    void channel_and_receive(float *x, int n) {
        chansim_set(ch, sim_snr.load(), sim_dop.load(), sim_dly.load(), sim_off.load(), SIM_REF_RMS);
        chansim_run(ch, x, n);
        receive(x, n);
    }

    void to_radio(float *x, int n) {
        float g = tx_level.load();
        for (int i = 0; i < n; i++) x[i] *= g;
        float p = peak_of(x, n);
        pk_rout = std::max(pk_rout, p);
        if (p >= 0.99f) clip_out_at = clk::now();
        if (rout.open) rout.dropped += (long)(n - (int)rout.ring->push(x, (size_t)n));
        spectrum(x, n);
    }

    void begin_tx() {
        mondrian_tx_reset(m);
        {
            std::lock_guard<std::mutex> g(station_mx);
            mondrian_tx_set_id(m, call.c_str(), grid.c_str());
        }
        if (mic.open) mic.ring->clear();
        if (dec_ok) ma_decoder_seek_to_pcm_frame(&dec, 0);
        if (cfg.mode == Mode::Radio) { rout.flush = false; key(true); }
        state = TxState::Transmit;
        tx_start = clk::now();
        note("Transmitting");
    }

    void end_tx() {
        float tail[2048];
        int n = mondrian_tx_end(m, tail);
        if (cfg.mode == Mode::Radio) {
            to_radio(tail, n);
            rout.flush = true;
            state = TxState::Ending;
            empty_seen = false;
        } else {
            channel_and_receive(tail, n);
            finish_tx();
        }
    }

    void finish_tx() {
        if (cfg.mode == Mode::Radio) {
            key(false);
            mondrian_rx_reset(m);          // after transmitting, as the library asks
            rx_fed = 0;
            if (rin.open) rin.ring->clear();
        }
        state = TxState::Receive;
        note("Receiving");
    }

    void step() {
        auto t0 = clk::now();
        bool radio_mode = cfg.mode == Mode::Radio;

        // push to talk, with the time-out timer
        bool req = ptt_req.load();
        if (!req) tot_latch = false;
        if (state == TxState::Transmit && tot_s.load() > 0 &&
            std::chrono::duration<double>(t0 - tx_start).count() > tot_s.load() && !tot_latch) {
            tot_latch = true;
            note("Transmit time-out reached: release PTT to clear");
        }
        bool want = req && !tot_latch;
        if (state == TxState::Receive && want) begin_tx();
        else if (state == TxState::Transmit && !want) end_tx();
        else if (state == TxState::Ending) {
            // unkey once the radio has played everything, plus the sound card's own buffer
            if (!rout.open || rout.ring->size() == 0) {
                if (!empty_seen) { empty_seen = true; empty_since = t0; }
                if (t0 - empty_since > 150ms) finish_tx();
            }
        }

        int ns = pull_source(src.data(), SOURCE_MAX);
        if (!radio_mode) {
            int nm;
            if (state == TxState::Transmit) {
                nm = mondrian_tx(m, src.data(), ns, modem.data());
                audio_s += (double)ns / SPEECH_RATE;
            } else {                       // the channel goes on: noise for as long as the source ran
                sim_carry += ns / 2.0;
                nm = (int)sim_carry;
                sim_carry -= nm;
                std::fill(modem.begin(), modem.begin() + nm, 0.0f);
            }
            if (nm > 0) channel_and_receive(modem.data(), nm);
        } else {
            if (state == TxState::Transmit) {
                int nm = mondrian_tx(m, src.data(), ns, modem.data());
                audio_s += (double)ns / SPEECH_RATE;
                to_radio(modem.data(), nm);
            }
            if (rin.open) {
                for (;;) {
                    int n = (int)rin.ring->pop(radio.data(), RX_CHUNK);
                    if (n == 0) break;
                    if (state == TxState::Receive) receive(radio.data(), n);
                }
            }
        }

        busy_s += std::chrono::duration<double>(clk::now() - t0).count();
        if (audio_s >= 0.5) { load = (float)(busy_s / audio_s); busy_s = audio_s = 0; }
        publish();
    }

    void publish() {
        Snapshot s;
        s.running = true;
        s.tx = state;
        s.tx_seconds = state == TxState::Receive ? 0 : std::chrono::duration<double>(clk::now() - tx_start).count();
        s.tx_timed_out = tot_latch;
        mondrian_rx_status(m, &s.status);
        s.scope_points = mondrian_rx_scope(m, s.iq, s.carrier_snr);
        s.impulse_points = mondrian_rx_impulse(m, s.impulse);
        s.search_serial = mondrian_rx_search(m, s.search);
        s.soft_total = mondrian_rx_data(m, s.soft, MONDRIAN_DATA_HIST);
        s.soft_n = (int)std::min<long>(s.soft_total, MONDRIAN_DATA_HIST);
        const float decay = 0.93f;         // per 5 ms step: about 60 dB a second
        s.lvl_mic = pk_mic; s.lvl_radio_in = pk_rin; s.lvl_radio_out = pk_rout; s.lvl_speaker = pk_spk;
        pk_mic *= decay; pk_rin *= decay; pk_rout *= decay; pk_spk *= decay;
        auto now = clk::now();
        s.clip_radio_in = now - clip_in_at < 1s;
        s.clip_radio_out = now - clip_out_at < 1s;
        s.dsp_load = load;
        s.speaker_queue_ms = spk.open ? spk.ring->size() * 1000.0f / SPEECH_RATE : 0;
        s.dropped = mic.dropped + spk.dropped + rin.dropped + rout.dropped;
        {
            std::lock_guard<std::mutex> g(rec_mx);
            s.recording = rec_ok;
            s.record_file = rec_file;
        }

        if (s.status.sync != (int)was_sync) {
            char b[96];
            if (s.status.sync) std::snprintf(b, sizeof b, "Locked, tuning %+.1f Hz", s.status.freq_offset);
            else std::snprintf(b, sizeof b, "Signal gone");
            note(b);
            was_sync = s.status.sync != 0;
        }

        std::lock_guard<std::mutex> g(out_mx);
        if (s.status.sync && s.status.callsign[0]) {
            std::time_t t = std::time(nullptr);
            auto it = std::find_if(heard.begin(), heard.end(), [&](const HeardStation &h) { return h.callsign == s.status.callsign; });
            if (it == heard.end()) {
                heard.insert(heard.begin(), HeardStation{s.status.callsign, s.status.grid, s.status.snr_db, t, t});
                if (heard.size() > 200) heard.pop_back();
                log.push_back(clock_text(t, "%H:%M:%S  ") + "Heard " + s.status.callsign + " " + s.status.grid);
            } else {
                it->last = t; it->snr_db = s.status.snr_db; it->grid = s.status.grid;
            }
        }
        snap = s;
    }
};

// ------------------------------------------------------------------ Engine
Engine::Engine(bool null_audio) : p_(std::make_unique<Impl>(null_audio)) {
    if (!p_->ctx_ok) p_->note("No audio system could be opened");
}

Engine::~Engine() {
    stop();
    stop_recording();
    if (p_->m) mondrian_close(p_->m);
    if (p_->ctx_ok) ma_context_uninit(&p_->ctx);
}

bool Engine::load_weights(const std::string &path, std::string &err) {
    stop();
    std::lock_guard<std::mutex> g(p_->lib);
    if (p_->m) { mondrian_close(p_->m); p_->m = nullptr; }
    auto t0 = clk::now();
    p_->m = mondrian_open(path.c_str());
    if (!p_->m) { err = "Cannot load the weights from " + path; p_->note(err); return false; }
    char b[64];
    std::snprintf(b, sizeof b, " (%.2f s)", std::chrono::duration<double>(clk::now() - t0).count());
    p_->note("Weights loaded: " + path + b);
    return true;
}

bool Engine::has_weights() const { return p_->m != nullptr; }

DeviceList Engine::devices() {
    p_->enumerate();
    DeviceList l;
    for (auto &d : p_->capture_info) l.capture.push_back(d.name);
    for (auto &d : p_->playback_info) l.playback.push_back(d.name);
    return l;
}

bool Engine::start(const EngineConfig &c, std::string &err) {
    stop();
    auto &p = *p_;
    if (!p.m) { err = "No weights loaded."; return false; }
    if (!p.ctx_ok) { err = "No audio system."; return false; }
    p.cfg = c;
    bool radio = c.mode == Mode::Radio;
    p.note(radio ? "Starting: radio" : "Starting: simulator");

    if (!c.source_file) p.open_device(p.mic, ma_device_type_capture, c.mic, SPEECH_RATE, 1 << 17, "microphone", err);
    p.open_device(p.spk, ma_device_type_playback, c.speaker, SPEECH_RATE, 1 << 18, "speaker", err);
    p.spk.prebuffer = SPEECH_RATE / 10;          // 100 ms cushion against the receiver's 120 ms bursts
    if (radio) {
        p.open_device(p.rin, ma_device_type_capture, c.radio_in, MODEM_RATE, 1 << 16, "radio input", err);
        p.open_device(p.rout, ma_device_type_playback, c.radio_out, MODEM_RATE, 1 << 16, "radio output", err);
        p.rout.prebuffer = MODEM_RATE / 10;      // the stream to the radio may not have gaps
    }

    p.line = radio ? (PttLine)c.ptt_line : PttLine::None;
    if (p.line != PttLine::None) {
        std::string e;
        if (c.ptt_port.empty()) { err += "No PTT port chosen. "; p.line = PttLine::None; }
        else if (!p.ptt.open(c.ptt_port, e)) { err += "PTT: " + e + ". "; p.note("PTT: " + e); p.line = PttLine::None; }
        else p.note("PTT on " + c.ptt_port);
    }

    if (c.source_file) {
        ma_decoder_config dc = ma_decoder_config_init(ma_format_f32, 1, SPEECH_RATE);
        p.dec_ok = ma_decoder_init_file(c.source_path.c_str(), &dc, &p.dec) == MA_SUCCESS;
        if (!p.dec_ok) { err += "Cannot read " + c.source_path + ". "; p.note("Cannot read " + c.source_path); }
        else p.note("Transmitting from " + c.source_path);
    }
    if (!radio) p.ch = chansim_open((unsigned)std::time(nullptr));

    {
        std::lock_guard<std::mutex> g(p.lib);
        mondrian_tx_reset(p.m);
        mondrian_rx_reset(p.m);
        p.state = TxState::Receive;
        p.rx_fed = 0; p.sim_carry = 0; p.tot_latch = false; p.was_sync = false;
        p.busy_s = p.audio_s = 0; p.load = 0;
    }
    for (Stream *s : {&p.mic, &p.spk, &p.rin, &p.rout})
        if (s->open && ma_device_start(&s->dev) != MA_SUCCESS) { err += "A sound device would not start. "; p.close_device(*s); }

    p.quit = false;
    p.worker = std::thread([&p] { p.run(); });
    p.running = true;
    return err.empty();
}

void Engine::stop() {
    auto &p = *p_;
    if (!p.running) return;
    p.quit = true;
    if (p.worker.joinable()) p.worker.join();
    for (Stream *s : {&p.mic, &p.spk, &p.rin, &p.rout}) p.close_device(*s);
    p.ptt.close();
    if (p.ch) { chansim_close(p.ch); p.ch = nullptr; }
    if (p.dec_ok) { ma_decoder_uninit(&p.dec); p.dec_ok = false; }
    p.running = false;
    std::lock_guard<std::mutex> g(p.out_mx);
    p.snap = Snapshot{};
}

bool Engine::running() const { return p_->running; }

bool Engine::set_station(const std::string &callsign, const std::string &grid) {
    {
        std::lock_guard<std::mutex> g(p_->lib);
        if (p_->m && mondrian_tx_set_id(p_->m, callsign.c_str(), grid.c_str()) != 0) return false;
    }
    std::lock_guard<std::mutex> g(p_->station_mx);
    p_->call = callsign;
    p_->grid = grid;
    return true;
}

void Engine::set_ptt(bool on) { p_->ptt_req = on; }

void Engine::set_levels(float mic_gain_db, float tx_level_db, float rx_volume_db) {
    p_->mic_gain = db_to_lin(mic_gain_db);
    p_->tx_level = db_to_lin(tx_level_db);
    p_->rx_volume = db_to_lin(rx_volume_db);
    p_->spk.gain = p_->rx_volume.load();
}

void Engine::set_tx_timeout(int seconds) { p_->tot_s = seconds; }

void Engine::set_channel(float snr_db, float doppler_hz, float delay_ms, float offset_hz) {
    p_->sim_snr = snr_db; p_->sim_dop = doppler_hz; p_->sim_dly = delay_ms; p_->sim_off = offset_hz;
}

bool Engine::start_recording(const std::string &dir, std::string &err) {
    stop_recording();
    std::string name = "mondrian-" + clock_text(std::time(nullptr), "%Y%m%d-%H%M%S") + ".wav";
    std::string path = dir.empty() ? name : dir + "/" + name;
    std::lock_guard<std::mutex> g(p_->rec_mx);
    ma_encoder_config c = ma_encoder_config_init(ma_encoding_format_wav, ma_format_s16, 1, SPEECH_RATE);
    if (ma_encoder_init_file(path.c_str(), &c, &p_->enc) != MA_SUCCESS) { err = "Cannot write " + path; return false; }
    p_->rec_ok = true;
    p_->rec_file = path;
    return true;
}

void Engine::stop_recording() {
    std::lock_guard<std::mutex> g(p_->rec_mx);
    if (!p_->rec_ok) return;
    ma_encoder_uninit(&p_->enc);
    p_->rec_ok = false;
}

void Engine::snapshot(Snapshot &out) {
    std::lock_guard<std::mutex> g(p_->out_mx);
    out = p_->snap;
}

void Engine::take_spectrum(std::vector<float> &rows) {
    std::lock_guard<std::mutex> g(p_->out_mx);
    rows.swap(p_->spec_rows);
    p_->spec_rows.clear();
}

std::vector<HeardStation> Engine::heard() {
    std::lock_guard<std::mutex> g(p_->out_mx);
    return p_->heard;
}

void Engine::clear_heard() {
    std::lock_guard<std::mutex> g(p_->out_mx);
    p_->heard.clear();
}

std::vector<std::string> Engine::take_log() {
    std::lock_guard<std::mutex> g(p_->out_mx);
    std::vector<std::string> v(p_->log.begin(), p_->log.end());
    p_->log.clear();
    return v;
}
