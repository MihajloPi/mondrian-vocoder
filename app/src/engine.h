// The audio engine. Sound devices move samples through lock-free rings; one
// worker thread owns the Mondrian codec and does all of its work, as
// docs/library.md asks (never on an audio thread, one thread per
// mondrian_t, one receiver per process).
#pragma once
#include <atomic>
#include <cstdint>
#include <ctime>
#include <memory>
#include <string>
#include <vector>

#include "mondrian.h"

enum class Mode { Radio = 0, Simulator = 1 };
enum class TxState { Receive, Transmit, Ending };

struct DeviceList {
    std::vector<std::string> capture, playback;   // names; the first entry of each is the default
};

struct HeardStation {
    std::string callsign, grid;
    float snr_db;
    std::time_t first, last;
};

// Everything the windows draw, copied out of the worker in one piece.
struct Snapshot {
    bool running = false;
    TxState tx = TxState::Receive;
    double tx_seconds = 0;          // length of the current transmission
    bool tx_timed_out = false;
    mondrian_status_t status{};
    int scope_points = 0;           // 0 while unlocked
    float iq[MONDRIAN_SCOPE_POINTS * 2]{};
    float carrier_snr[MONDRIAN_CARRIERS]{};
    int impulse_points = 0;
    float impulse[MONDRIAN_IMPULSE_POINTS]{};
    long search_serial = 0;
    float search[MONDRIAN_SEARCH_POINTS]{};
    int soft_n = 0;
    long soft_total = 0;
    float soft[MONDRIAN_DATA_HIST]{};
    // peak levels, linear, with a short hold
    float lvl_mic = 0, lvl_radio_in = 0, lvl_radio_out = 0, lvl_speaker = 0;
    bool clip_radio_in = false, clip_radio_out = false;
    float dsp_load = 0;             // fraction of real time spent in the codec
    float speaker_queue_ms = 0;
    long dropped = 0;               // samples lost to full queues (the worker fell behind)
    bool recording = false;
    std::string record_file;
};

// What start() opens and how. Device names as in DeviceList; "" = default.
struct EngineConfig {
    Mode mode = Mode::Simulator;
    std::string mic, speaker, radio_in, radio_out;
    int ptt_line = 0;               // PttLine
    std::string ptt_port;
    bool source_file = false;
    std::string source_path;
};

class Engine {
public:
    // null_audio: miniaudio's silent null devices instead of the sound cards (tests).
    explicit Engine(bool null_audio = false);
    ~Engine();

    // Loads (or reloads) the weights. Stops the engine first. False on failure.
    bool load_weights(const std::string &path, std::string &err);
    bool has_weights() const;

    DeviceList devices();           // enumerates again

    // Opens the devices and starts the worker. False and err on failure;
    // what could be opened stays running (for example a missing radio).
    bool start(const EngineConfig &cfg, std::string &err);
    void stop();
    bool running() const;

    // Station ID for the next transmission. False if the callsign cannot be sent.
    bool set_station(const std::string &callsign, const std::string &grid);

    // Live controls, any thread, any time.
    void set_ptt(bool on);
    void set_levels(float mic_gain_db, float tx_level_db, float rx_volume_db);
    void set_tx_timeout(int seconds);
    void set_channel(float snr_db, float doppler_hz, float delay_ms, float offset_hz);

    // Recording of the received speech, as 16-bit WAV files in dir.
    bool start_recording(const std::string &dir, std::string &err);
    void stop_recording();

    void snapshot(Snapshot &out);
    // Spectrum rows (dB, 0 to 4 kHz in SPECTRUM_BINS) since the last call.
    static constexpr int SPECTRUM_BINS = 256;
    void take_spectrum(std::vector<float> &rows);
    std::vector<HeardStation> heard();
    void clear_heard();
    // Messages for the log window since the last call.
    std::vector<std::string> take_log();

    struct Impl;
private:
    std::unique_ptr<Impl> p_;
};
