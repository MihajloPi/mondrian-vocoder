// What the app remembers between runs, and where things live on each system.
#ifndef MONDRIAN_APP_SRC_SETTINGS_H_
#define MONDRIAN_APP_SRC_SETTINGS_H_
#include <string>

struct Settings {
  // station
  std::string callsign, grid;
  // operating mode: 0 radio, 1 simulator
  int mode = 1;
  // audio devices by name; "" is the system default
  std::string mic_device, speaker_device, radio_in_device, radio_out_device;
  float mic_gain_db = 0.0f, tx_level_db = -6.0f, rx_volume_db = 0.0f;
  // push to talk
  int ptt_line = 0;  // PttLine
  std::string ptt_port;
  bool ptt_toggle = false;  // click to start, click to stop (else: hold)
  int tx_timeout_s = 180;
  // simulator
  float sim_snr_db = 10.0f, sim_doppler_hz = 0.0f, sim_delay_ms = 0.0f,
        sim_offset_hz = 0.0f;
  // transmit audio from a file instead of the microphone
  bool source_file = false;
  std::string source_path;
  // where received speech is recorded
  std::string record_dir;
  std::string weights_path;
  bool viewports = false;  // ImGui windows may leave the main window

  bool Load(const std::string& path);
  bool Save(const std::string& path) const;
};

namespace paths {
// Per-user configuration folder, created if missing (UTF-8).
std::string ConfigDir();
// Folder of the running program (UTF-8).
std::string ExeDir();
// The user's home (or Documents on Windows), for recordings.
std::string DocumentsDir();
// First weights file that exists: the hint, then next to the program, the
// macOS bundle, an installed copy. "" if none. No path of the build machine
// is compiled in: the build copies the weights next to the program.
std::string FindWeights(const std::string& hint);
// The example speech clip shipped with the program, "" if there is none.
std::string FindExample();
bool Exists(const std::string& path);
std::string Join(const std::string& a, const std::string& b);  // normalised
std::string Parent(const std::string& path);
}  // namespace paths

#endif  // MONDRIAN_APP_SRC_SETTINGS_H_
