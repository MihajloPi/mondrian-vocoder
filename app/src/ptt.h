// Push-to-talk through a serial port's RTS or DTR line (a USB interface, a
// keying transistor, or a radio that keys on RTS/DTR of its CAT port).
#pragma once
#include <string>
#include <vector>

enum class PttLine { None = 0, Rts = 1, Dtr = 2, Both = 3 };

class SerialPtt {
public:
    ~SerialPtt() { close(); }
    // Opens the port with both lines released. Returns false and sets err on failure.
    bool open(const std::string &port, std::string &err);
    void close();
    bool is_open() const;
    // Keys or releases the selected lines.
    bool key(PttLine line, bool on);
    static std::vector<std::string> list_ports();

private:
#ifdef _WIN32
    void *h_ = nullptr;
#else
    int fd_ = -1;
#endif
};
