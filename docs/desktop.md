# The desktop app

`mondrian-desktop` (`Mondrian.app` on macOS) puts Mondrian between your microphone, your
speaker and an SSB radio, or between your voice and a simulated HF channel. It runs on
Windows, macOS and Linux.

It is built from `desktop_app/` with the rest of the repository. The window is
[Dear ImGui](https://github.com/ocornut/imgui) (docking branch) on GLFW and OpenGL 3, and
sound goes through [miniaudio](https://miniaud.io): WASAPI on Windows, Core Audio on macOS,
and ALSA, PulseAudio or JACK on Linux. CMake downloads all three the first time it configures.

## Building

You need CMake 3.20 or later, a C and C++17 compiler, and an internet connection for the
first configure.

```sh
cmake -B build
cmake --build build --config Release
ctest --test-dir build -C Release      # includes the app's engine, run without a window
```

- **Windows:** Visual Studio 2019 or later, or MinGW-w64.
  The program is `build\bin\Release\mondrian-desktop.exe` with Visual Studio, and
  `build\bin\mondrian-desktop.exe` otherwise.
- **macOS:** Xcode's command-line tools; macOS 10.15 or later.
  The program is `build/bin/Mondrian.app`, with the weights inside. The first time you
  start it, macOS asks whether it may use the microphone.
- **Linux:** the X11 and OpenGL development packages. On Debian and Ubuntu:
  `sudo apt install libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libxext-dev libgl1-mesa-dev`.
  On Fedora: `sudo dnf install libX11-devel libXrandr-devel libXinerama-devel libXcursor-devel libXi-devel mesa-libGL-devel`.
  The program is `build/bin/mondrian-desktop`. It runs under Wayland through XWayland; add
  `-DGLFW_BUILD_WAYLAND=ON` (with the Wayland development packages) for native Wayland.
  `-DMONDRIAN_SYSTEM_GLFW=ON` uses an installed GLFW instead of downloading it.

The weights are copied next to the program, so the `bin` folder can be moved or zipped as a
whole. `cpack --config build/CPackConfig.cmake` makes that zip (or a `.tar.gz` on Linux).
The program looks for `mondrian.bin` next to itself, then inside the macOS bundle, then in
`../share/mondrian`, then in this repository. `--weights PATH` and Settings > Model override
that search.

To use Mondrian Lite, give the path of `weights/mondrian_lite.bin` in either place. It needs
about a quarter of the computing and works with stations that use the full model. The
packages contain only `mondrian.bin`.

## Simulator mode

Your voice goes through the transmitter, a two-path HF channel and the receiver, and you hear
what comes out. The channel controls (SNR in 3 kHz, fading, second-path delay, tuning error)
can be changed while you talk. Settings > What to transmit can loop a sound file (WAV, FLAC or
MP3) instead of the microphone; `examples/speech.wav` is the default.

Hold the PTT button or the space bar to transmit. In the simulator the receiver keeps
listening while you transmit, so the displays and the speech follow you live.

## Radio mode

| Setting | |
|---|---|
| Microphone | what you speak into (16 kHz) |
| Speaker | where received speech plays |
| Radio input | the sound card that hears the receiver: USB, 8 kHz or more |
| Radio output | the sound card that feeds the transmitter's modulation input |

The radio needs setting up as [on_the_air.md](on_the_air.md) describes in full. In short:

- Use upper sideband with a filter at least 2.4 kHz wide.
- Turn off the speech processor, equalizer and noise reduction (use the data mode if the
  radio has one). On receive, turn off noise reduction, the noise blanker and the notch filter.
- Set **TX level** so that the ALC does not move. The signal's peaks are about 3 dB above its
  average. The *Radio out* meter shows what is sent.
- Set the radio's receive audio so that *Radio in* never shows CLIP.

**Push to talk.** You can key the radio in one of three ways:
- with VOX;
- by hand, while holding PTT in the app;
- through a serial port: RTS, DTR or both, on a USB interface or on the radio's own CAT port.
  The lines are released as soon as the port opens.

PTT is held (button or space bar) or, with "Click to start, click to stop", latched. After
PTT is released, the app sends the end-of-transmission marker and waits until the sound card
has played it. Only then does it release PTT and reset the receiver. A time-out (180 s by
default) ends a transmission that is left on; release PTT to clear it.

The station ID (callsign and grid) is sent on the slow data channel. It takes up to two
characters, a digit, then up to three letters; the field turns red for a callsign that
cannot be sent.

## The windows

Every window can be docked, tabbed with others, floated or closed (View brings it back). With
View > *Windows can leave the main window*, they can be dragged out onto other monitors.
View > Reset layout puts everything back.

| Window | What it shows |
|---|---|
| Operate | mode, PTT, lock, SNR, tuning error, station, levels, recording |
| Settings | station, sound devices, what to transmit, push to talk, the simulated channel, the model |
| Waterfall | the radio audio from 0 to 4 kHz (what is sent while transmitting); the lines mark 350 and 2650 Hz |
| Constellation | the equalized symbols of the last frame: voice in blue, station ID carriers in yellow |
| Carriers | the SNR of each of the 47 carriers; a fade from multipath shows as a notch |
| Channel | the impulse response from the latest pilot; a second path shows as a second peak |
| Acquisition | the pilot correlation while searching; a lock needs a peak of about 9 |
| Slow data | the soft bits of the station ID channel, newest on the right |
| Stations heard | every decoded callsign, with grid, SNR, first and last heard |
| Log | locks, losses, stations, device and PTT messages |

**Record received speech** writes what the receiver decodes to a 16-bit WAV file
(`mondrian-YYYYMMDD-HHMMSS.wav`) in the folder set under Settings > Recording.

## Where settings are kept

| | |
|---|---|
| Windows | `%APPDATA%\Mondrian` |
| macOS | `~/Library/Application Support/Mondrian` |
| Linux | `$XDG_CONFIG_HOME/mondrian`, else `~/.config/mondrian` |

`settings.txt` holds the settings and `layout.ini` the window layout. Delete them to start
afresh.

## How it is put together

| File | |
|---|---|
| `desktop_app/src/engine.cpp` | sound devices, the codec on one worker thread, PTT, the simulator, the spectrum, recording |
| `desktop_app/include/ring.h` | the lock-free queues between the sound callbacks and the worker |
| `desktop_app/src/ptt.cpp` | serial-port PTT, Windows and POSIX |
| `desktop_app/src/ui.cpp` | the windows |
| `desktop_app/src/main.cpp` | GLFW, OpenGL, fonts, the theme, `--self-test` |
| `desktop_app/src/settings.cpp` | settings and the places files live on each system |

The sound callbacks only move samples in and out of queues. A single worker thread owns the
`Mondrian` and does all the coding, every 5 ms, as [library.md](library.md) asks. The receiver's
output plays through a 100 ms cushion, because speech comes out of it in 120 ms lumps.

`mondrian-desktop --self-test examples/speech.wav` checks the whole engine without opening a
window. It transmits the file as W1AW FN31 through the simulated channel, in real time, on
miniaudio's silent null devices. It passes when the receiver locks, reads the callsign, and
lets go at the end marker. `ctest` runs it.
