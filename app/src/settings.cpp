#include "settings.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shlobj.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#include <climits>
#else
#include <unistd.h>
#include <climits>
#endif

namespace fs = std::filesystem;

// UTF-8 std::string <-> filesystem path, the same way on every system.
static fs::path u8(const std::string &s) {
#if defined(__cpp_char8_t)
    return fs::path(std::u8string(s.begin(), s.end()));
#else
    return fs::u8path(s);
#endif
}
static std::string from_path(const fs::path &p) {
    auto s = p.u8string();
    return std::string(s.begin(), s.end());
}

namespace paths {

bool exists(const std::string &path) {
    std::error_code ec;
    return !path.empty() && fs::is_regular_file(u8(path), ec);
}

std::string join(const std::string &a, const std::string &b) { return from_path((u8(a) / u8(b)).lexically_normal()); }

std::string parent(const std::string &path) { return from_path(u8(path).parent_path()); }

#ifdef _WIN32
static std::string narrow(const wchar_t *w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string s(n > 0 ? n - 1 : 0, '\0');
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, w, -1, &s[0], n, nullptr, nullptr);
    return s;
}
static std::string known_folder(REFKNOWNFOLDERID id) {
    PWSTR p = nullptr;
    std::string s;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p))) s = narrow(p);
    CoTaskMemFree(p);
    return s;
}
#endif

static std::string home() {
#ifdef _WIN32
    return known_folder(FOLDERID_Profile);
#else
    const char *h = std::getenv("HOME");
    return h ? h : ".";
#endif
}

std::string config_dir() {
    std::string d;
#ifdef _WIN32
    d = join(known_folder(FOLDERID_RoamingAppData), "Mondrian");
#elif defined(__APPLE__)
    d = join(home(), "Library/Application Support/Mondrian");
#else
    const char *x = std::getenv("XDG_CONFIG_HOME");
    d = join(x && *x ? x : join(home(), ".config"), "mondrian");
#endif
    std::error_code ec;
    fs::create_directories(u8(d), ec);
    return d;
}

std::string documents_dir() {
#ifdef _WIN32
    std::string d = known_folder(FOLDERID_Documents);
    return d.empty() ? home() : d;
#else
    return home();
#endif
}

std::string exe_dir() {
#ifdef _WIN32
    wchar_t buf[32768];
    DWORD n = GetModuleFileNameW(nullptr, buf, 32768);
    if (!n || n >= 32768) return ".";
    return from_path(fs::path(buf).parent_path());
#elif defined(__APPLE__)
    char buf[PATH_MAX];
    uint32_t size = sizeof buf;
    if (_NSGetExecutablePath(buf, &size) != 0) return ".";
    std::error_code ec;
    fs::path p = fs::canonical(buf, ec);
    return from_path((ec ? fs::path(buf) : p).parent_path());
#else
    char buf[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", buf, sizeof buf - 1);
    if (n <= 0) return ".";
    buf[n] = 0;
    return from_path(fs::path(buf).parent_path());
#endif
}

std::string find_weights(const std::string &hint) {
    std::string e = exe_dir();
    const std::string candidates[] = {
        hint,
        join(e, "mondrian.bin"),
        join(e, "weights/mondrian.bin"),
        join(e, "../Resources/mondrian.bin"),          // macOS bundle
        join(e, "../share/mondrian/mondrian.bin"),     // installed on Linux
        join(e, "../weights/mondrian.bin"),
    };
    for (const auto &c : candidates)
        if (exists(c)) return c;
    return "";
}

std::string find_example() {
    std::string e = exe_dir();
    const std::string candidates[] = {
        join(e, "example/speech.wav"),                 // build folder, Windows install
        join(e, "../Resources/speech.wav"),            // macOS bundle
        join(e, "../share/mondrian/speech.wav"),       // installed on Linux
        join(e, "../example/speech.wav"),
    };
    for (const auto &c : candidates)
        if (exists(c)) return c;
    return "";
}

}  // namespace paths

// ----------------------------------------------------------------- the file
// Plain "key = value" lines; unknown keys are ignored, missing keys keep defaults.
bool Settings::load(const std::string &path) {
    std::ifstream f(u8(path));
    if (!f) return false;
    std::map<std::string, std::string> kv;
    std::string line;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        size_t eq = line.find('=');
        if (line.empty() || line[0] == '#' || eq == std::string::npos) continue;
        auto trim = [](std::string s) {
            size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
            return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
        };
        kv[trim(line.substr(0, eq))] = trim(line.substr(eq + 1));
    }
    auto str = [&](const char *k, std::string &v) { auto it = kv.find(k); if (it != kv.end()) v = it->second; };
    auto num = [&](const char *k, float &v) { auto it = kv.find(k); if (it != kv.end()) v = (float)std::atof(it->second.c_str()); };
    auto integer = [&](const char *k, int &v) { auto it = kv.find(k); if (it != kv.end()) v = std::atoi(it->second.c_str()); };
    auto flag = [&](const char *k, bool &v) { auto it = kv.find(k); if (it != kv.end()) v = it->second == "1" || it->second == "true"; };
    str("callsign", callsign); str("grid", grid);
    integer("mode", mode);
    str("mic_device", mic_device); str("speaker_device", speaker_device);
    str("radio_in_device", radio_in_device); str("radio_out_device", radio_out_device);
    num("mic_gain_db", mic_gain_db); num("tx_level_db", tx_level_db); num("rx_volume_db", rx_volume_db);
    integer("ptt_line", ptt_line); str("ptt_port", ptt_port); flag("ptt_toggle", ptt_toggle);
    integer("tx_timeout_s", tx_timeout_s);
    num("sim_snr_db", sim_snr_db); num("sim_doppler_hz", sim_doppler_hz);
    num("sim_delay_ms", sim_delay_ms); num("sim_offset_hz", sim_offset_hz);
    flag("source_file", source_file); str("source_path", source_path);
    str("record_dir", record_dir); str("weights_path", weights_path);
    flag("viewports", viewports);
    return true;
}

bool Settings::save(const std::string &path) const {
    std::ostringstream o;
    o << "# Mondrian settings\n";
    o << "callsign = " << callsign << "\ngrid = " << grid << "\nmode = " << mode << "\n";
    o << "mic_device = " << mic_device << "\nspeaker_device = " << speaker_device << "\n";
    o << "radio_in_device = " << radio_in_device << "\nradio_out_device = " << radio_out_device << "\n";
    o << "mic_gain_db = " << mic_gain_db << "\ntx_level_db = " << tx_level_db << "\nrx_volume_db = " << rx_volume_db << "\n";
    o << "ptt_line = " << ptt_line << "\nptt_port = " << ptt_port << "\nptt_toggle = " << (ptt_toggle ? 1 : 0) << "\n";
    o << "tx_timeout_s = " << tx_timeout_s << "\n";
    o << "sim_snr_db = " << sim_snr_db << "\nsim_doppler_hz = " << sim_doppler_hz << "\n";
    o << "sim_delay_ms = " << sim_delay_ms << "\nsim_offset_hz = " << sim_offset_hz << "\n";
    o << "source_file = " << (source_file ? 1 : 0) << "\nsource_path = " << source_path << "\n";
    o << "record_dir = " << record_dir << "\nweights_path = " << weights_path << "\n";
    o << "viewports = " << (viewports ? 1 : 0) << "\n";
    std::ofstream f(u8(path), std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f << o.str();
    return (bool)f;
}
