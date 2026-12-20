#include "ui.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <vector>

#include "engine.h"
#include "imgui.h"
#include "imgui_internal.h"   // DockBuilder, for the first layout
#include "imgui_stdlib.h"
#include "ptt.h"
#include "settings.h"

#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif

namespace {

// The palette of the project's own pictures.
const ImU32 RED = IM_COL32(0xd3, 0x26, 0x1d, 255);
const ImU32 BLUE = IM_COL32(0x3a, 0x6e, 0xd0, 255);
const ImU32 YELLOW = IM_COL32(0xf2, 0xc6, 0x1b, 255);
const ImU32 PAPER = IM_COL32(0xf3, 0xef, 0xe4, 255);
const ImU32 GREY = IM_COL32(0x8a, 0x86, 0x7c, 255);
const ImU32 GRID = IM_COL32(0x3a, 0x38, 0x33, 255);
const ImU32 PLOT_BG = IM_COL32(0x10, 0x0f, 0x0c, 255);

constexpr int WF_W = Engine::SPECTRUM_BINS;   // 0 to 4 kHz
constexpr int WF_H = 256;                     // rows, 32 ms each: about 8 s

const char *WIN_OPERATE = "Operate", *WIN_SETTINGS = "Settings", *WIN_WATERFALL = "Waterfall",
           *WIN_SCOPE = "Constellation", *WIN_CARRIERS = "Carriers", *WIN_IMPULSE = "Channel",
           *WIN_SEARCH = "Acquisition", *WIN_DATA = "Slow data", *WIN_HEARD = "Stations heard", *WIN_LOG = "Log";

float lin_to_db(float x) { return 20.0f * std::log10(std::max(x, 1e-6f)); }

// A plot area: an invisible button the size of the plot, a background, and a
// mapping from data to screen.
struct Plot {
    ImDrawList *dl;
    ImVec2 a, b;
    float x0, x1, y0, y1;
    ImVec2 at(float x, float y) const {
        return ImVec2(a.x + (x - x0) / (x1 - x0) * (b.x - a.x), b.y - (y - y0) / (y1 - y0) * (b.y - a.y));
    }
    void hline(float y, ImU32 c, float t = 1) const { dl->AddLine(at(x0, y), at(x1, y), c, t); }
    void vline(float x, ImU32 c, float t = 1) const { dl->AddLine(at(x, y0), at(x, y1), c, t); }
    void label(float x, float y, const char *s, ImU32 c = GREY) const { dl->AddText(at(x, y), c, s); }
};

Plot begin_plot(const char *id, ImVec2 size, float x0, float x1, float y0, float y1) {
    size.x = std::max(size.x, 40.0f);
    size.y = std::max(size.y, 40.0f);
    ImGui::InvisibleButton(id, size);
    Plot p{ImGui::GetWindowDrawList(), ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), x0, x1, y0, y1};
    p.dl->AddRectFilled(p.a, p.b, PLOT_BG);
    p.dl->PushClipRect(p.a, p.b, true);
    return p;
}

void end_plot(const Plot &p) {
    p.dl->PopClipRect();
    p.dl->AddRect(p.a, p.b, GRID);
}

// Horizontal peak meter, -60 to 0 dBFS.
void meter(const char *label, float lin, bool clip) {
    ImGui::TextUnformatted(label);
    ImGui::SameLine(ImGui::GetFontSize() * 6.5f);
    float w = ImGui::GetContentRegionAvail().x - ImGui::GetFontSize() * 4.5f, h = ImGui::GetFrameHeight() * 0.6f;
    ImVec2 a = ImGui::GetCursorScreenPos();
    a.y += (ImGui::GetFrameHeight() - h) * 0.5f;
    ImVec2 b(a.x + std::max(w, 20.0f), a.y + h);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    float db = lin_to_db(lin), f = std::clamp((db + 60.0f) / 60.0f, 0.0f, 1.0f);
    dl->AddRectFilled(a, b, PLOT_BG);
    ImU32 c = db > -1.0f || clip ? RED : db > -12.0f ? YELLOW : BLUE;
    dl->AddRectFilled(a, ImVec2(a.x + (b.x - a.x) * f, b.y), c);
    for (int t = -50; t < 0; t += 10) {
        float x = a.x + (b.x - a.x) * (t + 60) / 60.0f;
        dl->AddLine(ImVec2(x, a.y), ImVec2(x, b.y), GRID);
    }
    ImGui::Dummy(ImVec2(b.x - a.x, ImGui::GetFrameHeight()));
    ImGui::SameLine();
    if (clip) ImGui::TextColored(ImColor(RED), "CLIP");
    else if (db < -90) ImGui::TextDisabled("  --");
    else ImGui::Text("%4.0f dB", db);
}

bool device_combo(const char *label, std::string &sel, const std::vector<std::string> &names) {
    bool changed = false;
    if (ImGui::BeginCombo(label, sel.empty() ? "System default" : sel.c_str())) {
        if (ImGui::Selectable("System default", sel.empty())) { sel.clear(); changed = true; }
        for (size_t i = 0; i < names.size(); i++) {
            ImGui::PushID((int)i);
            if (ImGui::Selectable(names[i].c_str(), names[i] == sel)) { sel = names[i]; changed = true; }
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    return changed;
}

void help(const char *text) {
    ImGui::SameLine();
    ImGui::TextDisabled("(?)");
    if (ImGui::BeginItemTooltip()) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28.0f);
        ImGui::TextUnformatted(text);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

// Waterfall colours: dark, blue, red, yellow, white.
ImU32 heat(float t) {
    static const float stops[][3] = {{0.04f, 0.04f, 0.05f}, {0.11f, 0.29f, 0.61f}, {0.83f, 0.15f, 0.11f},
                                     {0.95f, 0.78f, 0.11f}, {1.0f, 1.0f, 0.95f}};
    t = std::clamp(t, 0.0f, 1.0f) * 4.0f;
    int i = std::min((int)t, 3);
    float f = t - i;
    auto mix = [&](int c) { return (int)(255 * (stops[i][c] + (stops[i + 1][c] - stops[i][c]) * f)); };
    return IM_COL32(mix(0), mix(1), mix(2), 255);
}

}  // namespace

struct App::State {
    GLFWwindow *window;
    float scale;
    Settings cfg;
    std::string settings_path, ini_path;
    Engine engine;
    DeviceList devices;
    std::vector<std::string> ports;
    Snapshot snap;
    std::string error, weights_error;
    bool station_ok = true;
    bool ptt_latched = false, ptt_button = false;
    bool need_layout = false, quit = false, show_about = false, show_demo = false;
    bool dirty = false, started = false;
    double last_save = 0;
    bool open[10] = {true, true, true, true, true, true, true, true, true, true};

    // waterfall
    unsigned int tex = 0;
    std::vector<ImU32> pixels;
    std::vector<float> rows;
    float spectrum[WF_W]{};
    float floor_db = -80.0f;
    bool auto_range = true;
    float range_lo = -90.0f, range_hi = -20.0f;

    std::vector<std::string> log;
    bool log_scroll = false;
};

App::App(GLFWwindow *window, const std::string &weights_override, float ui_scale) : s_(std::make_unique<State>()) {
    State &s = *s_;
    s.window = window;
    s.scale = ui_scale;
    std::string dir = paths::config_dir();
    s.settings_path = paths::join(dir, "settings.txt");
    s.ini_path = paths::join(dir, "layout.ini");
    s.need_layout = !paths::exists(s.ini_path);
    ImGui::GetIO().IniFilename = s.ini_path.c_str();
    s.cfg.load(s.settings_path);
    if (s.cfg.record_dir.empty()) s.cfg.record_dir = paths::documents_dir();
    if (s.cfg.source_path.empty()) {
#ifdef MONDRIAN_SOURCE_WEIGHTS
        // the example in the source tree: weights/mondrian.bin -> example/speech.wav
        std::string ex = paths::join(paths::parent(paths::parent(MONDRIAN_SOURCE_WEIGHTS)), "example/speech.wav");
        if (paths::exists(ex)) s.cfg.source_path = ex;
#endif
    }
    if (s.cfg.viewports) ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_ViewportsEnable;

    s.pixels.assign((size_t)WF_W * WF_H, heat(0));
    glGenTextures(1, &s.tex);
    glBindTexture(GL_TEXTURE_2D, s.tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, WF_W, WF_H, 0, GL_RGBA, GL_UNSIGNED_BYTE, s.pixels.data());

    s.devices = s.engine.devices();
    s.ports = SerialPtt::list_ports();

    std::string w = paths::find_weights(!weights_override.empty() ? weights_override : s.cfg.weights_path);
    if (w.empty()) s.weights_error = "The weights file mondrian.bin was not found. Give its path under Settings > Model.";
    else if (!s.engine.load_weights(w, s.weights_error)) {}
    else s.cfg.weights_path = w;

    s.station_ok = s.engine.set_station(s.cfg.callsign, s.cfg.grid);
    s.engine.set_levels(s.cfg.mic_gain_db, s.cfg.tx_level_db, s.cfg.rx_volume_db);
    s.engine.set_tx_timeout(s.cfg.tx_timeout_s);
    s.engine.set_channel(s.cfg.sim_snr_db, s.cfg.sim_doppler_hz, s.cfg.sim_delay_ms, s.cfg.sim_offset_hz);
}

App::~App() {
    s_->engine.stop();
    s_->cfg.save(s_->settings_path);
    if (s_->tex) glDeleteTextures(1, &s_->tex);
}

bool App::viewports_enabled() const { return (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable) != 0; }
bool App::quit_requested() const { return s_->quit; }

// ------------------------------------------------------------------ helpers
static void restart(App::State &s) {
    s.error.clear();
    if (!s.engine.has_weights()) return;
    EngineConfig c;
    c.mode = (Mode)s.cfg.mode;
    c.mic = s.cfg.mic_device;
    c.speaker = s.cfg.speaker_device;
    c.radio_in = s.cfg.radio_in_device;
    c.radio_out = s.cfg.radio_out_device;
    c.ptt_line = s.cfg.ptt_line;
    c.ptt_port = s.cfg.ptt_port;
    c.source_file = s.cfg.source_file;
    c.source_path = s.cfg.source_path;
    s.ptt_latched = false;
    s.engine.set_ptt(false);
    s.engine.start(c, s.error);
    s.dirty = true;
}

static void default_layout(ImGuiID dock, ImVec2 size) {
    ImGui::DockBuilderRemoveNode(dock);
    ImGui::DockBuilderAddNode(dock, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(dock, size);
    ImGuiID left, right, left_top, left_bottom, top, rest, mid, bottom, scope, carriers, b1, b2;
    ImGui::DockBuilderSplitNode(dock, ImGuiDir_Left, 0.30f, &left, &right);
    ImGui::DockBuilderSplitNode(left, ImGuiDir_Up, 0.52f, &left_top, &left_bottom);
    ImGui::DockBuilderSplitNode(right, ImGuiDir_Up, 0.36f, &top, &rest);
    ImGui::DockBuilderSplitNode(rest, ImGuiDir_Up, 0.56f, &mid, &bottom);
    ImGui::DockBuilderSplitNode(mid, ImGuiDir_Left, 0.42f, &scope, &carriers);
    ImGui::DockBuilderSplitNode(bottom, ImGuiDir_Left, 0.5f, &b1, &b2);
    ImGui::DockBuilderDockWindow(WIN_OPERATE, left_top);
    ImGui::DockBuilderDockWindow(WIN_SETTINGS, left_bottom);
    ImGui::DockBuilderDockWindow(WIN_WATERFALL, top);
    ImGui::DockBuilderDockWindow(WIN_SCOPE, scope);
    ImGui::DockBuilderDockWindow(WIN_CARRIERS, carriers);
    ImGui::DockBuilderDockWindow(WIN_IMPULSE, b1);
    ImGui::DockBuilderDockWindow(WIN_SEARCH, b1);
    ImGui::DockBuilderDockWindow(WIN_DATA, b2);
    ImGui::DockBuilderDockWindow(WIN_HEARD, b2);
    ImGui::DockBuilderDockWindow(WIN_LOG, b2);
    ImGui::DockBuilderFinish(dock);
}

// ------------------------------------------------------------------ windows
static void operate_window(App::State &s) {
    const Snapshot &n = s.snap;
    float fs = ImGui::GetFontSize();

    int mode = s.cfg.mode;
    ImGui::TextUnformatted("Mode");
    ImGui::SameLine(fs * 6.5f);
    bool changed = ImGui::RadioButton("Radio", &mode, 0);
    ImGui::SameLine();
    changed |= ImGui::RadioButton("Simulated HF channel", &mode, 1);
    if (changed && mode != s.cfg.mode) { s.cfg.mode = mode; restart(s); }

    // push to talk
    bool tx = n.tx != TxState::Receive;
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Button, tx ? RED : IM_COL32(0x2a, 0x28, 0x22, 255));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, tx ? IM_COL32(0xe0, 0x40, 0x30, 255) : IM_COL32(0x3a, 0x38, 0x30, 255));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, RED);
    char label[96];
    if (n.tx == TxState::Transmit)
        std::snprintf(label, sizeof label, "TRANSMITTING  %d:%02d###ptt", (int)n.tx_seconds / 60, (int)n.tx_seconds % 60);
    else if (n.tx == TxState::Ending) std::snprintf(label, sizeof label, "ending...###ptt");
    else std::snprintf(label, sizeof label, s.cfg.ptt_toggle ? "PTT  (click or Space)###ptt" : "PTT  (hold, or hold Space)###ptt");
    bool can_tx = n.running;
    ImGui::BeginDisabled(!can_tx);
    if (ImGui::Button(label, ImVec2(-1, fs * 4.0f)) && s.cfg.ptt_toggle) s.ptt_latched = !s.ptt_latched;
    s.ptt_button = !s.cfg.ptt_toggle && ImGui::IsItemActive();
    ImGui::EndDisabled();
    ImGui::PopStyleColor(3);
    if (n.tx_timed_out) ImGui::TextColored(ImColor(RED), "Time-out: transmission stopped. Release PTT.");

    // status
    ImGui::Spacing();
    ImGui::Separator();
    const mondrian_status_t &st = n.status;
    // In the simulator the receiver listens while you transmit, so show it then too.
    bool rx_hidden = tx && s.cfg.mode == 0;
    if (!n.running) ImGui::TextColored(ImColor(GREY), "STOPPED");
    else if (rx_hidden) ImGui::TextColored(ImColor(RED), "TRANSMITTING");
    else if (st.sync) ImGui::TextColored(ImColor(YELLOW), "LOCKED");
    else ImGui::TextColored(ImColor(GREY), "SEARCHING");
    if (n.running && !rx_hidden && st.sync) {
        ImGui::SameLine(fs * 8);
        ImGui::Text("SNR %5.1f dB   tuning %+6.1f Hz", st.snr_db, st.freq_offset);
    }
    ImGui::TextUnformatted("Station");
    ImGui::SameLine(fs * 8);
    if (st.callsign[0]) ImGui::TextColored(ImColor(PAPER), "%s  %s", st.callsign, st.grid);
    else ImGui::TextDisabled("none decoded");
    ImGui::Separator();

    // levels
    bool radio = s.cfg.mode == 0;
    meter(s.cfg.source_file ? "File" : "Microphone", n.lvl_mic, false);
    meter(radio ? "Radio in" : "Channel", n.lvl_radio_in, n.clip_radio_in);
    if (radio) meter("Radio out", n.lvl_radio_out, n.clip_radio_out);
    meter("Speaker", n.lvl_speaker, false);

    ImGui::PushItemWidth(-fs * 7);
    bool lv = ImGui::SliderFloat("Mic gain", &s.cfg.mic_gain_db, -20, 30, "%+.0f dB");
    if (radio) {
        lv |= ImGui::SliderFloat("TX level", &s.cfg.tx_level_db, -40, 0, "%.0f dB");
        help("Level into the radio. Raise it until the ALC just starts to move, then back off. The signal's peaks are about 3 dB above its average.");
    }
    lv |= ImGui::SliderFloat("Volume", &s.cfg.rx_volume_db, -40, 12, "%+.0f dB");
    ImGui::PopItemWidth();
    if (lv) { s.engine.set_levels(s.cfg.mic_gain_db, s.cfg.tx_level_db, s.cfg.rx_volume_db); s.dirty = true; }

    if (!radio) {
        ImGui::PushItemWidth(-fs * 7);
        bool ch = ImGui::SliderFloat("SNR", &s.cfg.sim_snr_db, -10, 40, "%.0f dB in 3 kHz");
        ImGui::PopItemWidth();
        if (ch) { s.engine.set_channel(s.cfg.sim_snr_db, s.cfg.sim_doppler_hz, s.cfg.sim_delay_ms, s.cfg.sim_offset_hz); s.dirty = true; }
    }

    ImGui::Separator();
    if (n.recording) {
        if (ImGui::Button("Stop recording")) s.engine.stop_recording();
        ImGui::SameLine();
        ImGui::TextColored(ImColor(RED), "REC");
        ImGui::SameLine();
        ImGui::TextDisabled("%s", n.record_file.c_str());
    } else if (ImGui::Button("Record received speech")) {
        std::string e;
        if (!s.engine.start_recording(s.cfg.record_dir, e)) s.error = e;
    }
    ImGui::TextDisabled("Codec load %.1f%% of real time   speaker queue %.0f ms%s", n.dsp_load * 100, n.speaker_queue_ms,
                        n.dropped ? "   (samples dropped)" : "");

    if (!s.weights_error.empty()) ImGui::TextColored(ImColor(RED), "%s", s.weights_error.c_str());
    if (!s.error.empty()) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(ImColor(RED), "%s", s.error.c_str());
        ImGui::PopTextWrapPos();
    }
}

static void settings_window(App::State &s) {
    float fs = ImGui::GetFontSize();
    ImGui::PushItemWidth(-fs * 8);
    bool radio = s.cfg.mode == 0;

    if (ImGui::CollapsingHeader("Station", ImGuiTreeNodeFlags_DefaultOpen)) {
        bool e = ImGui::InputText("Callsign", &s.cfg.callsign, ImGuiInputTextFlags_CharsUppercase | ImGuiInputTextFlags_CharsNoBlank);
        e |= ImGui::InputText("Grid", &s.cfg.grid, ImGuiInputTextFlags_CharsUppercase | ImGuiInputTextFlags_CharsNoBlank);
        if (e) { s.station_ok = s.engine.set_station(s.cfg.callsign, s.cfg.grid); s.dirty = true; }
        if (!s.station_ok) ImGui::TextColored(ImColor(RED), "This callsign cannot be sent: up to two characters, a digit, up to three letters.");
        else ImGui::TextDisabled("Sent with the voice every 4.8 s. The grid may be empty or 4 characters.");
    }

    if (ImGui::CollapsingHeader("Audio devices", ImGuiTreeNodeFlags_DefaultOpen)) {
        bool c = false;
        if (!s.cfg.source_file) c |= device_combo("Microphone", s.cfg.mic_device, s.devices.capture);
        c |= device_combo("Speaker", s.cfg.speaker_device, s.devices.playback);
        if (radio) {
            c |= device_combo("Radio input", s.cfg.radio_in_device, s.devices.capture);
            help("The sound card that hears the radio's receiver audio (USB, 8 kHz or more).");
            c |= device_combo("Radio output", s.cfg.radio_out_device, s.devices.playback);
            help("The sound card that feeds the radio's modulation input. Use upper sideband with a filter at least 2.4 kHz wide, and turn off the speech processor, equalizer and noise reduction.");
        }
        if (ImGui::Button("Refresh list")) { s.devices = s.engine.devices(); }
        ImGui::SameLine();
        if (ImGui::Button("Restart audio")) c = true;
        if (c) restart(s);
    }

    if (ImGui::CollapsingHeader("What to transmit")) {
        bool c = false;
        int src = s.cfg.source_file ? 1 : 0;
        c |= ImGui::RadioButton("Microphone", &src, 0);
        ImGui::SameLine();
        c |= ImGui::RadioButton("Sound file, looped", &src, 1);
        s.cfg.source_file = src == 1;
        if (s.cfg.source_file) {
            c |= ImGui::InputText("File", &s.cfg.source_path, ImGuiInputTextFlags_EnterReturnsTrue);
            ImGui::TextDisabled("WAV, FLAC or MP3; press Enter to use it.");
        }
        if (c) restart(s);
    }

    if (radio && ImGui::CollapsingHeader("Push to talk", ImGuiTreeNodeFlags_DefaultOpen)) {
        bool c = false;
        const char *lines[] = {"None (VOX, or key the radio yourself)", "Serial port RTS", "Serial port DTR", "Serial port RTS and DTR"};
        c |= ImGui::Combo("Keying", &s.cfg.ptt_line, lines, 4);
        if (s.cfg.ptt_line != 0) {
            if (ImGui::BeginCombo("Port", s.cfg.ptt_port.empty() ? "choose..." : s.cfg.ptt_port.c_str())) {
                for (auto &p : s.ports)
                    if (ImGui::Selectable(p.c_str(), p == s.cfg.ptt_port)) { s.cfg.ptt_port = p; c = true; }
                ImGui::EndCombo();
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("Rescan")) s.ports = SerialPtt::list_ports();
        }
        if (ImGui::Checkbox("Click to start, click to stop", &s.cfg.ptt_toggle)) { s.ptt_latched = false; s.dirty = true; }
        if (ImGui::SliderInt("Time-out", &s.cfg.tx_timeout_s, 0, 600, s.cfg.tx_timeout_s ? "%d s" : "off")) {
            s.engine.set_tx_timeout(s.cfg.tx_timeout_s);
            s.dirty = true;
        }
        if (c) restart(s);
    }

    if (!radio && ImGui::CollapsingHeader("Simulated channel", ImGuiTreeNodeFlags_DefaultOpen)) {
        bool c = ImGui::SliderFloat("SNR##sim", &s.cfg.sim_snr_db, -10, 40, "%.0f dB in 3 kHz");
        c |= ImGui::SliderFloat("Fading", &s.cfg.sim_doppler_hz, 0, 5, s.cfg.sim_doppler_hz > 0 ? "%.1f Hz Doppler" : "none");
        c |= ImGui::SliderFloat("Second path", &s.cfg.sim_delay_ms, 0, 7, "%.1f ms later");
        c |= ImGui::SliderFloat("Tuning error", &s.cfg.sim_offset_hz, -200, 200, "%+.0f Hz");
        if (ImGui::Button("No fading")) { s.cfg.sim_doppler_hz = 0; s.cfg.sim_delay_ms = 0; c = true; }
        ImGui::SameLine();
        if (ImGui::Button("Moderate fading (1 Hz, 2 ms)")) { s.cfg.sim_doppler_hz = 1; s.cfg.sim_delay_ms = 2; c = true; }
        if (c) { s.engine.set_channel(s.cfg.sim_snr_db, s.cfg.sim_doppler_hz, s.cfg.sim_delay_ms, s.cfg.sim_offset_hz); s.dirty = true; }
        ImGui::TextDisabled("Your voice goes through the transmitter, a two-path fading\nchannel with noise, and the receiver, as on the air.");
    }

    if (ImGui::CollapsingHeader("Recording")) {
        if (ImGui::InputText("Folder", &s.cfg.record_dir)) s.dirty = true;
    }

    if (ImGui::CollapsingHeader("Model")) {
        ImGui::InputText("Weights", &s.cfg.weights_path);
        if (ImGui::Button("Load")) {
            s.weights_error.clear();
            if (s.engine.load_weights(s.cfg.weights_path, s.weights_error)) restart(s);
            s.dirty = true;
        }
        ImGui::TextDisabled("Both ends need the same model.");
    }
    ImGui::PopItemWidth();
}

static void waterfall_window(App::State &s) {
    float fs = ImGui::GetFontSize();
    ImGui::Checkbox("Auto range", &s.auto_range);
    if (!s.auto_range) {
        ImGui::SameLine();
        ImGui::SetNextItemWidth(fs * 14);
        ImGui::DragFloatRange2("dB", &s.range_lo, &s.range_hi, 0.5f, -140, 20, "%.0f", "%.0f");
    }
    ImVec2 avail = ImGui::GetContentRegionAvail();
    float spec_h = std::max(avail.y * 0.28f, fs * 3);
    float lo = s.auto_range ? s.floor_db - 6 : s.range_lo, hi = s.auto_range ? s.floor_db + 50 : s.range_hi;

    Plot p = begin_plot("##spectrum", ImVec2(avail.x, spec_h), 0, 4000, lo, hi);
    for (int f = 500; f < 4000; f += 500) p.vline((float)f, GRID);
    p.dl->AddRectFilled(p.at(350, hi), p.at(2650, lo), IM_COL32(0x1c, 0x4a, 0x9c, 40));
    std::vector<ImVec2> pts(WF_W);
    for (int k = 0; k < WF_W; k++) pts[k] = p.at(k * 4000.0f / WF_W, s.spectrum[k]);
    p.dl->AddPolyline(pts.data(), WF_W, YELLOW, 0, 1.2f);
    end_plot(p);

    ImVec2 img(avail.x, std::max(ImGui::GetContentRegionAvail().y - fs * 1.4f, fs * 2));
    ImVec2 a = ImGui::GetCursorScreenPos();
    ImGui::Image((ImTextureID)(intptr_t)s.tex, img);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    for (float f : {350.0f, 2650.0f}) {
        float x = a.x + f / 4000.0f * img.x;
        dl->AddLine(ImVec2(x, a.y), ImVec2(x, a.y + img.y), IM_COL32(0xf3, 0xef, 0xe4, 90));
    }
    // frequency scale
    ImVec2 c = ImGui::GetCursorScreenPos();
    for (int f = 0; f <= 4000; f += 500) {
        char b[16];
        std::snprintf(b, sizeof b, "%d", f);
        float x = c.x + f / 4000.0f * img.x - ImGui::CalcTextSize(b).x * (f == 4000 ? 1.0f : f == 0 ? 0.0f : 0.5f);
        dl->AddText(ImVec2(x, c.y), GREY, b);
    }
    ImGui::Dummy(ImVec2(img.x, fs * 1.2f));
}

static void update_waterfall(App::State &s) {
    s.engine.take_spectrum(s.rows);
    int nr = (int)(s.rows.size() / WF_W);
    if (!nr) return;
    for (int r = 0; r < nr; r++) {
        const float *row = &s.rows[(size_t)r * WF_W];
        // the noise floor: a low percentile of the row, smoothed
        std::vector<float> sorted(row, row + WF_W);
        std::nth_element(sorted.begin(), sorted.begin() + WF_W / 5, sorted.end());
        s.floor_db += 0.05f * (sorted[WF_W / 5] - s.floor_db);
        for (int k = 0; k < WF_W; k++) s.spectrum[k] += 0.3f * (row[k] - s.spectrum[k]);
        float lo = s.auto_range ? s.floor_db - 6 : s.range_lo, hi = s.auto_range ? s.floor_db + 50 : s.range_hi;
        std::memmove(s.pixels.data() + WF_W, s.pixels.data(), sizeof(ImU32) * WF_W * (WF_H - 1));
        for (int k = 0; k < WF_W; k++) s.pixels[k] = heat((row[k] - lo) / (hi - lo));
    }
    glBindTexture(GL_TEXTURE_2D, s.tex);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, WF_W, WF_H, GL_RGBA, GL_UNSIGNED_BYTE, s.pixels.data());
}

static void scope_window(const Snapshot &n) {
    ImVec2 avail = ImGui::GetContentRegionAvail();
    float side = std::min(avail.x, avail.y);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail.x - side) * 0.5f);
    const float R = 2.0f;
    Plot p = begin_plot("##iq", ImVec2(side, side), -R, R, -R, R);
    p.hline(0, GRID); p.vline(0, GRID);
    ImVec2 c = p.at(0, 0);
    p.dl->AddCircle(c, (p.b.x - p.a.x) / (2 * R), GRID, 64);
    float r = std::max(1.5f, side / 160.0f);
    for (int i = 0; i < n.scope_points; i++) {
        int j = i / MONDRIAN_CARRIERS, k = i % MONDRIAN_CARRIERS;
        bool slot = (k - 5 - 3 * j) % 15 == 0 && k >= 5 + 3 * j;   // the slow-data carriers of symbol j
        p.dl->AddCircleFilled(p.at(n.iq[2 * i], n.iq[2 * i + 1]), r, slot ? YELLOW : IM_COL32(0x9d, 0xb8, 0xef, 200), 8);
    }
    if (!n.scope_points) p.label(-R * 0.95f, R * 0.95f, "no signal");
    else p.label(-R * 0.95f, R * 0.95f, "voice: blue   station ID: yellow");
    end_plot(p);
}

static void carriers_window(const Snapshot &n) {
    ImVec2 avail = ImGui::GetContentRegionAvail();
    float fs = ImGui::GetFontSize();
    Plot p = begin_plot("##car", ImVec2(avail.x, avail.y - fs * 1.3f), 0, MONDRIAN_CARRIERS, -5, 35);
    for (int db = 0; db <= 30; db += 10) p.hline((float)db, GRID);
    if (n.scope_points)
        for (int k = 0; k < MONDRIAN_CARRIERS; k++) {
            float v = std::clamp(n.carrier_snr[k], -5.0f, 35.0f);
            ImU32 c = v < 3 ? RED : v < 10 ? YELLOW : BLUE;
            p.dl->AddRectFilled(p.at(k + 0.12f, v), p.at(k + 0.88f, -5), c);
        }
    for (int db = 0; db <= 30; db += 10) {      // labels last, over the bars
        char b[8];
        std::snprintf(b, sizeof b, "%d dB", db);
        ImVec2 at = p.at(0.2f, db + 3.5f), sz = ImGui::CalcTextSize(b);
        p.dl->AddRectFilled(at, ImVec2(at.x + sz.x, at.y + sz.y), IM_COL32(0x10, 0x0f, 0x0c, 190));
        p.dl->AddText(at, GREY, b);
    }
    end_plot(p);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 c = ImGui::GetCursorScreenPos();
    const char *labels[] = {"350 Hz", "1500 Hz", "2650 Hz"};
    float xs[] = {0.0f, 0.5f, 1.0f};
    for (int i = 0; i < 3; i++) {
        float w = ImGui::CalcTextSize(labels[i]).x;
        dl->AddText(ImVec2(c.x + avail.x * xs[i] - w * xs[i], c.y), GREY, labels[i]);
    }
    ImGui::Dummy(ImVec2(avail.x, fs));
}

static void impulse_window(const Snapshot &n) {
    ImVec2 avail = ImGui::GetContentRegionAvail();
    // 64 points 0.125 ms apart, from -1.5 ms
    Plot p = begin_plot("##imp", avail, -1.5f, -1.5f + 0.125f * MONDRIAN_IMPULSE_POINTS, 0, 1.1f);
    for (int t = -1; t <= 6; t++) { p.vline((float)t, GRID); char b[8]; std::snprintf(b, sizeof b, "%d ms", t); p.label(t + 0.05f, 1.08f, b); }
    p.vline(0, GREY);
    if (n.impulse_points) {
        float mx = *std::max_element(n.impulse, n.impulse + n.impulse_points);
        std::vector<ImVec2> pts(n.impulse_points);
        for (int i = 0; i < n.impulse_points; i++) pts[i] = p.at(-1.5f + 0.125f * i, n.impulse[i] / (mx + 1e-20f));
        p.dl->AddPolyline(pts.data(), (int)pts.size(), YELLOW, 0, 1.5f);
    } else p.label(2.0f, 0.5f, "no signal");
    end_plot(p);
}

static void search_window(const Snapshot &n) {
    ImGui::TextDisabled("Pilot correlation over one 240 ms frame pair; a lock needs a peak of about %.0f. Searches: %ld",
                        MONDRIAN_SEARCH_THRESHOLD, n.search_serial);
    ImVec2 avail = ImGui::GetContentRegionAvail();
    float mx = std::max(15.0f, *std::max_element(n.search, n.search + MONDRIAN_SEARCH_POINTS) * 1.1f);
    Plot p = begin_plot("##search", avail, 0, MONDRIAN_SEARCH_POINTS, 0, mx);
    p.hline(MONDRIAN_SEARCH_THRESHOLD, RED);
    std::vector<ImVec2> pts(MONDRIAN_SEARCH_POINTS);
    for (int i = 0; i < MONDRIAN_SEARCH_POINTS; i++) pts[i] = p.at((float)i, n.search[i]);
    p.dl->AddPolyline(pts.data(), MONDRIAN_SEARCH_POINTS, YELLOW, 0, 1.2f);
    end_plot(p);
}

static void data_window(const Snapshot &n) {
    ImGui::TextDisabled("Soft bits of the 25 bit/s station ID channel, newest right. Received: %ld", n.soft_total);
    ImVec2 avail = ImGui::GetContentRegionAvail();
    float mx = 1e-9f;
    for (int i = 0; i < n.soft_n; i++) mx = std::max(mx, std::fabs(n.soft[i]));
    Plot p = begin_plot("##data", avail, 0, MONDRIAN_DATA_HIST, -1.1f, 1.1f);
    p.hline(0, GREY);
    int off = MONDRIAN_DATA_HIST - n.soft_n;
    for (int i = 0; i < n.soft_n; i++) {
        float v = n.soft[i] / mx;
        p.dl->AddRectFilled(p.at(off + i + 0.15f, std::max(v, 0.0f)), p.at(off + i + 0.85f, std::min(v, 0.0f)), v >= 0 ? BLUE : YELLOW);
    }
    end_plot(p);
}

static void heard_window(App::State &s) {
    auto list = s.engine.heard();
    if (ImGui::SmallButton("Clear")) s.engine.clear_heard();
    if (ImGui::BeginTable("heard", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable)) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Callsign");
        ImGui::TableSetupColumn("Grid");
        ImGui::TableSetupColumn("SNR");
        ImGui::TableSetupColumn("First");
        ImGui::TableSetupColumn("Last");
        ImGui::TableHeadersRow();
        for (auto &h : list) {
            char a[16], b[16];
            std::tm t1{}, t2{};
#ifdef _WIN32
            localtime_s(&t1, &h.first); localtime_s(&t2, &h.last);
#else
            localtime_r(&h.first, &t1); localtime_r(&h.last, &t2);
#endif
            std::strftime(a, sizeof a, "%H:%M:%S", &t1);
            std::strftime(b, sizeof b, "%H:%M:%S", &t2);
            ImGui::TableNextRow();
            ImGui::TableNextColumn(); ImGui::TextColored(ImColor(YELLOW), "%s", h.callsign.c_str());
            ImGui::TableNextColumn(); ImGui::TextUnformatted(h.grid.c_str());
            ImGui::TableNextColumn(); ImGui::Text("%.1f dB", h.snr_db);
            ImGui::TableNextColumn(); ImGui::TextUnformatted(a);
            ImGui::TableNextColumn(); ImGui::TextUnformatted(b);
        }
        ImGui::EndTable();
    }
}

static void log_window(App::State &s) {
    if (ImGui::SmallButton("Clear")) s.log.clear();
    ImGui::BeginChild("lines", ImVec2(0, 0), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar);
    for (auto &l : s.log) ImGui::TextUnformatted(l.c_str());
    if (s.log_scroll) { ImGui::SetScrollHereY(1.0f); s.log_scroll = false; }
    ImGui::EndChild();
}

static void about_popup(App::State &s) {
    if (s.show_about) { ImGui::OpenPopup("About Mondrian"); s.show_about = false; }
    ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 34, 0));
    if (ImGui::BeginPopupModal("About Mondrian", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextColored(ImColor(YELLOW), "Mondrian %s", MONDRIAN_VERSION);
        ImGui::TextWrapped("Multicarrier OFDM Neural Digital Radio with an Integrated Autoencoder Network. "
                           "Neural digital voice for HF radio, by Pieter Ibelings (N4IP).");
        ImGui::Spacing();
        ImGui::TextWrapped("Your voice goes through an ordinary SSB transmitter as a 2.4 kHz wide signal "
                           "(350 to 2650 Hz, upper sideband) and comes back as 16 kHz speech.");
        ImGui::Spacing();
        ImGui::TextWrapped("In many countries amateur transmissions may not hide their meaning. The signal is "
                           "specified in docs/waveform.md and the code and weights are public. Check the rules "
                           "where you are before you transmit.");
        ImGui::Spacing();
        ImGui::TextDisabled("MIT license. Dear ImGui, GLFW and miniaudio are used under their own licenses.");
        if (ImGui::Button("Close", ImVec2(-1, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

// --------------------------------------------------------------------- frame
void App::frame() {
    State &s = *s_;
    ImGuiIO &io = ImGui::GetIO();

    // the engine starts on the first frame, once the window is up
    if (!s.started) { s.started = true; restart(s); }

    for (auto &l : s.engine.take_log()) { s.log.push_back(l); s.log_scroll = true; }
    if (s.log.size() > 2000) s.log.erase(s.log.begin(), s.log.begin() + 500);
    update_waterfall(s);
    s.engine.snapshot(s.snap);

    // push to talk: the button, or the space bar while no text field has the keyboard
    if (s.snap.tx_timed_out && s.cfg.ptt_toggle) s.ptt_latched = false;
    bool space = !io.WantTextInput && ImGui::IsKeyDown(ImGuiKey_Space);
    if (s.cfg.ptt_toggle && !io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Space, false)) s.ptt_latched = !s.ptt_latched;
    bool ptt = s.snap.running && (s.cfg.ptt_toggle ? s.ptt_latched : (s.ptt_button || space));
    s.engine.set_ptt(ptt);

    if (ImGui::BeginMainMenuBar()) {
        if (ImGui::BeginMenu("File")) {
            if (ImGui::MenuItem("Restart audio")) restart(s);
            ImGui::Separator();
            if (ImGui::MenuItem("Quit")) s.quit = true;
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("View")) {
            const char *names[] = {WIN_OPERATE, WIN_SETTINGS, WIN_WATERFALL, WIN_SCOPE, WIN_CARRIERS,
                                   WIN_IMPULSE, WIN_SEARCH, WIN_DATA, WIN_HEARD, WIN_LOG};
            for (int i = 0; i < 10; i++) ImGui::MenuItem(names[i], nullptr, &s.open[i]);
            ImGui::Separator();
            if (ImGui::MenuItem("Reset layout")) { s.need_layout = true; for (bool &o : s.open) o = true; }
            if (ImGui::MenuItem("Windows can leave the main window", nullptr, &s.cfg.viewports)) {
                if (s.cfg.viewports) io.ConfigFlags |= ImGuiConfigFlags_ViewportsEnable;
                else io.ConfigFlags &= ~ImGuiConfigFlags_ViewportsEnable;
                s.dirty = true;
            }
            ImGui::MenuItem("Dear ImGui demo", nullptr, &s.show_demo);
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Help")) {
            if (ImGui::MenuItem("About Mondrian")) s.show_about = true;
            ImGui::EndMenu();
        }
        // status at the right of the menu bar
        const mondrian_status_t &st = s.snap.status;
        char right[128];
        if (s.snap.tx != TxState::Receive) std::snprintf(right, sizeof right, "TX");
        else if (st.sync) std::snprintf(right, sizeof right, "LOCKED  %.1f dB  %s", st.snr_db, st.callsign);
        else std::snprintf(right, sizeof right, s.snap.running ? "searching" : "stopped");
        float w = ImGui::CalcTextSize(right).x;
        ImGui::SameLine(ImGui::GetWindowWidth() - w - ImGui::GetStyle().ItemSpacing.x * 2);
        ImGui::TextColored(ImColor(s.snap.tx != TxState::Receive ? RED : st.sync ? YELLOW : GREY), "%s", right);
        ImGui::EndMainMenuBar();
    }

    ImGuiID dock = ImGui::GetID("MondrianDock");
    if (s.need_layout) {
        default_layout(dock, ImGui::GetMainViewport()->WorkSize);
        s.need_layout = false;
    }
    ImGui::DockSpaceOverViewport(dock, ImGui::GetMainViewport());

    // Begin/End always in pairs: a window's close button clears its flag inside Begin.
    auto window = [&](int i, const char *name, auto draw) {
        if (!s.open[i]) return;
        if (ImGui::Begin(name, &s.open[i])) draw();
        ImGui::End();
    };
    window(0, WIN_OPERATE, [&] { operate_window(s); });
    window(1, WIN_SETTINGS, [&] { settings_window(s); });
    window(2, WIN_WATERFALL, [&] { waterfall_window(s); });
    window(3, WIN_SCOPE, [&] { scope_window(s.snap); });
    window(4, WIN_CARRIERS, [&] { carriers_window(s.snap); });
    window(5, WIN_IMPULSE, [&] { impulse_window(s.snap); });
    window(6, WIN_SEARCH, [&] { search_window(s.snap); });
    window(7, WIN_DATA, [&] { data_window(s.snap); });
    window(8, WIN_HEARD, [&] { heard_window(s); });
    window(9, WIN_LOG, [&] { log_window(s); });
    if (s.show_demo) ImGui::ShowDemoWindow(&s.show_demo);
    about_popup(s);

    double now = ImGui::GetTime();
    if (s.dirty && now - s.last_save > 2.0) { s.cfg.save(s.settings_path); s.dirty = false; s.last_save = now; }
}
