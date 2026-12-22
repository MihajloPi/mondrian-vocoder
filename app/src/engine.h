// The audio engine. Sound devices move samples through lock-free rings; one
// worker thread owns the Mondrian codec and does all of its work, as
// docs/library.md asks (never on an audio thread, one thread per
// Mondrian, one receiver per process).
#ifndef MONDRIAN_APP_SRC_ENGINE_H_
#define MONDRIAN_APP_SRC_ENGINE_H_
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
  std::vector<std::string> capture,
      playback;  // names; the first entry of each is the default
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
  double tx_seconds = 0;  // length of the current transmission
  bool tx_timed_out = false;
  MondrianStatus status{};
  int scope_points = 0;  // 0 while unlocked
  float iq[kMondrianScopePoints * 2]{};
  float carrier_snr[kMondrianCarriers]{};
  int impulse_points = 0;
  float impulse[kMondrianImpulsePoints]{};
  long search_serial = 0;
  float search[kMondrianSearchPoints]{};
  int soft_n = 0;
  long soft_total = 0;
  float soft[kMondrianDataHist]{};
  // peak levels, linear, with a short hold
  float lvl_mic = 0, lvl_radio_in = 0, lvl_radio_out = 0, lvl_speaker = 0;
  bool clip_radio_in = false, clip_radio_out = false;
  float dsp_load = 0;  // fraction of real time spent in the codec
  float speaker_queue_ms = 0;
  long dropped = 0;  // samples lost to full queues (the worker fell behind)
  bool recording = false;
  std::string record_file;
};

// What start() opens and how. Device names as in DeviceList; "" = default.
struct EngineConfig {
  Mode mode = Mode::Simulator;
  std::string mic, speaker, radio_in, radio_out;
  int ptt_line = 0;  // PttLine
  std::string ptt_port;
  bool source_file = false;
  std::string source_path;
};

class Engine {
 public:
  // null_audio: miniaudio's silent null devices instead of the sound cards
  // (tests).
  explicit Engine(bool null_audio = false);
  ~Engine();

  // Loads (or reloads) the weights. Stops the engine first. False on failure.
  bool LoadWeights(const std::string& path, std::string& err);
  bool HasWeights() const;

  DeviceList Devices();  // enumerates again

  // Opens the devices and starts the worker. False and err on failure;
  // what could be opened stays running (for example a missing radio).
  bool Start(const EngineConfig& cfg, std::string& err);
  void Stop();
  bool Running() const;

  // Station ID for the next transmission. False if the callsign cannot be sent.
  bool SetStation(const std::string& callsign, const std::string& grid);

  // Live controls, any thread, any time.
  void SetPtt(bool on);
  void SetLevels(float mic_gain_db, float tx_level_db, float rx_volume_db);
  void SetTxTimeout(int seconds);
  void SetChannel(float snr_db, float doppler_hz, float delay_ms,
                  float offset_hz);

  // Recording of the received speech, as 16-bit WAV files in dir.
  bool StartRecording(const std::string& dir, std::string& err);
  void StopRecording();

  void TakeSnapshot(Snapshot& out);
  // Spectrum rows (dB, 0 to 4 kHz in kSpectrumBins) since the last call.
  static constexpr int kSpectrumBins = 256;
  void TakeSpectrum(std::vector<float>& rows);
  std::vector<HeardStation> Heard();
  void ClearHeard();
  // Messages for the log window since the last call.
  std::vector<std::string> TakeLog();

  struct Impl;

 private:
  std::unique_ptr<Impl> p_;
};

#endif  // MONDRIAN_APP_SRC_ENGINE_H_
