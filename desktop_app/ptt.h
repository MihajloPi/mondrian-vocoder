// Push-to-talk through a serial port's RTS or DTR line (a USB interface, a
// keying transistor, or a radio that keys on RTS/DTR of its CAT port).
#ifndef MONDRIAN_APP_SRC_PTT_H_
#define MONDRIAN_APP_SRC_PTT_H_
#include <string>
#include <vector>

enum class PttLine { None = 0, Rts = 1, Dtr = 2, Both = 3 };

class SerialPtt {
 public:
  ~SerialPtt() { Close(); }
  // Opens the port with both lines released. Returns false and sets err on
  // failure.
  bool Open(const std::string& port, std::string& err);
  void Close();
  bool IsOpen() const;
  // Keys or releases the selected lines.
  bool Key(PttLine line, bool on);
  static std::vector<std::string> ListPorts();

 private:
#ifdef _WIN32
  void* h_ = nullptr;
#else
  int fd_ = -1;
#endif
};

#endif  // MONDRIAN_APP_SRC_PTT_H_
