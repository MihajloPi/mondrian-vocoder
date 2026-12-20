#include "ptt.h"

#include <cstring>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

bool SerialPtt::open(const std::string &port, std::string &err) {
    close();
    std::string path = port.rfind("\\\\.\\", 0) == 0 ? port : "\\\\.\\" + port;   // COM10 and up need the prefix
    int wn = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
    std::wstring w(wn, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, &w[0], wn);
    HANDLE h = CreateFileW(w.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) { err = "cannot open " + port + " (error " + std::to_string(GetLastError()) + ")"; return false; }
    DCB dcb;
    std::memset(&dcb, 0, sizeof dcb);
    dcb.DCBlength = sizeof dcb;
    if (GetCommState(h, &dcb)) {
        dcb.fDtrControl = DTR_CONTROL_DISABLE;
        dcb.fRtsControl = RTS_CONTROL_DISABLE;
        dcb.fOutxCtsFlow = FALSE;
        dcb.fOutxDsrFlow = FALSE;
        SetCommState(h, &dcb);
    }
    EscapeCommFunction(h, CLRRTS);
    EscapeCommFunction(h, CLRDTR);
    h_ = h;
    return true;
}

void SerialPtt::close() {
    if (!h_) return;
    EscapeCommFunction((HANDLE)h_, CLRRTS);
    EscapeCommFunction((HANDLE)h_, CLRDTR);
    CloseHandle((HANDLE)h_);
    h_ = nullptr;
}

bool SerialPtt::is_open() const { return h_ != nullptr; }

bool SerialPtt::key(PttLine line, bool on) {
    if (!h_) return false;
    bool ok = true;
    if (line == PttLine::Rts || line == PttLine::Both) ok &= EscapeCommFunction((HANDLE)h_, on ? SETRTS : CLRRTS) != 0;
    if (line == PttLine::Dtr || line == PttLine::Both) ok &= EscapeCommFunction((HANDLE)h_, on ? SETDTR : CLRDTR) != 0;
    return ok;
}

std::vector<std::string> SerialPtt::list_ports() {
    std::vector<std::string> out;
    char target[512];
    for (int i = 1; i <= 256; i++) {
        std::string name = "COM" + std::to_string(i);
        if (QueryDosDeviceA(name.c_str(), target, sizeof target)) out.push_back(name);
    }
    return out;
}

#else  // POSIX: Linux, macOS, BSD
#include <fcntl.h>
#include <glob.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>

bool SerialPtt::open(const std::string &port, std::string &err) {
    close();
    int fd = ::open(port.c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd < 0) { err = "cannot open " + port + ": " + std::strerror(errno); return false; }
    // Opening a port raises RTS and DTR on most systems: drop them at once, and
    // keep them from being toggled again when the port closes.
    int bits = TIOCM_RTS | TIOCM_DTR;
    ioctl(fd, TIOCMBIC, &bits);
    struct termios t;
    if (tcgetattr(fd, &t) == 0) {
        t.c_cflag &= ~(tcflag_t)HUPCL;
        t.c_cflag |= CLOCAL;
#ifdef CRTSCTS
        t.c_cflag &= ~(tcflag_t)CRTSCTS;
#endif
        tcsetattr(fd, TCSANOW, &t);
    }
    fd_ = fd;
    return true;
}

void SerialPtt::close() {
    if (fd_ < 0) return;
    int bits = TIOCM_RTS | TIOCM_DTR;
    ioctl(fd_, TIOCMBIC, &bits);
    ::close(fd_);
    fd_ = -1;
}

bool SerialPtt::is_open() const { return fd_ >= 0; }

bool SerialPtt::key(PttLine line, bool on) {
    if (fd_ < 0) return false;
    int bits = 0;
    if (line == PttLine::Rts || line == PttLine::Both) bits |= TIOCM_RTS;
    if (line == PttLine::Dtr || line == PttLine::Both) bits |= TIOCM_DTR;
    if (!bits) return true;
    return ioctl(fd_, on ? TIOCMBIS : TIOCMBIC, &bits) == 0;
}

std::vector<std::string> SerialPtt::list_ports() {
    std::vector<std::string> out;
#ifdef __APPLE__
    const char *patterns[] = {"/dev/cu.*"};
#else
    const char *patterns[] = {"/dev/ttyUSB*", "/dev/ttyACM*", "/dev/serial/by-id/*", "/dev/ttyS[0-9]"};
#endif
    for (const char *p : patterns) {
        glob_t g;
        if (glob(p, 0, nullptr, &g) == 0)
            for (size_t i = 0; i < g.gl_pathc; i++) out.push_back(g.gl_pathv[i]);
        globfree(&g);
    }
    return out;
}
#endif
