# Getting started

From a fresh checkout to hearing Mondrian, in four steps:
1. Install the tools.
2. Build and test.
3. Send a file through the command line.
4. Talk through the desktop app.

## 1. Install the tools

You need [CMake](https://cmake.org) 3.20 or later, a C compiler, and (for the desktop app) a
C++17 compiler and an internet connection the first time you configure. Git is optional: the
app's dependencies are downloaded as archives.

| System | Install |
|---|---|
| Windows | [Visual Studio](https://visualstudio.microsoft.com/) 2019 or later with "Desktop development with C++" (it includes CMake), or the Build Tools alone. From a terminal: `winget install Kitware.CMake Microsoft.VisualStudio.2022.BuildTools`. MinGW-w64 (for example from MSYS2) works too. |
| macOS | `xcode-select --install`, then `brew install cmake` (or the installer from cmake.org) |
| Debian, Ubuntu | `sudo apt install build-essential cmake` and, for the app, `libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libxext-dev libgl1-mesa-dev` |
| Fedora | `sudo dnf install gcc gcc-c++ cmake` and, for the app, `libX11-devel libXrandr-devel libXinerama-devel libXcursor-devel libXi-devel mesa-libGL-devel` |

Only want the library and the command-line tool? You need just CMake and a C compiler, and
nothing is downloaded: add `-DMONDRIAN_BUILD_APP=OFF` below.

## 2. Build and test

From the top of the repository:

```sh
cmake -B build
cmake --build build --config Release --parallel
ctest --test-dir build -C Release
```

The first `cmake` downloads GLFW, Dear ImGui and miniaudio for the app; later ones do not.
`--config Release` and `-C Release` matter with Visual Studio and Xcode, which can build
several configurations; elsewhere the build is Release by default.

The tests:

| Test | What it checks |
|---|---|
| `reference_vectors` | the encoder, decoder and transmitter against vectors from the Python original |
| `example_loopback` | the library example: speech through the transmitter and receiver in 20 ms blocks |
| `wav_round_trip` | the command-line tool: a WAV file sent as W1AW FN31 and received again |
| `desktop_engine` | the desktop app's audio engine, without a window, on silent null sound devices |

All four should pass. If `reference_vectors` fails, the library was miscompiled.

Where the programs are:

| | Visual Studio, Xcode | everything else |
|---|---|---|
| command-line tool | `build/bin/Release/mondrian` | `build/bin/mondrian` |
| desktop app | `build/bin/Release/mondrian-desktop.exe` | `build/bin/mondrian-desktop` (`build/bin/Mondrian.app` on macOS) |

The rest of this page writes `build/bin/`; add `Release/` if your build has it.

### Packages and the Windows installer

```sh
cpack --config build/CPackConfig.cmake -C Release -B build/package
```

This makes `mondrian-0.2.0-win64.zip` on Windows (`.zip` on macOS, `.tar.gz` on Linux): the
programs, the model, the example clip and the documentation, ready to unpack and run
anywhere. No path of the build machine is compiled into the programs.

On Windows it also makes an installer, `mondrian-0.2.0-win64.exe`, if
[NSIS](https://nsis.sourceforge.io) is installed when CMake configures
(`winget install NSIS.NSIS`, then run `cmake -B build` again). The installer:
- puts Mondrian in `C:\Program Files\Mondrian`;
- lets you choose the desktop app, the command-line tool and the developer files;
- adds a Start menu entry, optionally a desktop icon and the tools on `PATH`;
- registers an uninstaller under Settings > Apps.

Built with Visual C++, the Visual C++ runtime DLLs go into the package as well. Your settings
(in `%APPDATA%\Mondrian`) stay when you uninstall.

Every push to GitHub builds the packages for all three systems, including the installer; they
are on the run's page under *Artifacts*.

## 3. A first transmission, on files

The command-line tool turns speech into the audio a radio would send, and that audio back into
speech:

```sh
build/bin/mondrian tx weights/mondrian.bin examples/speech.wav onair.wav W1AW FN31
build/bin/mondrian rx weights/mondrian.bin onair.wav heard.wav
```

The receiver reports as it goes:

```
   0.24 s  locked  offset +0.0 Hz
mean SNR while locked 22.0 dB, last offset +0.0 Hz, station W1AW FN31
```

- **`onair.wav`** is 8 kHz audio: what you would feed into an SSB transmitter. Opened in an
  audio editor, its spectrum fills 350 to 2650 Hz.
- **`heard.wav`** is the decoded 16 kHz speech. Listen to it next to `examples/speech.wav`.

There was no noise between the two, so this is the best the system can sound. To hear it on a
poor channel, use the simulator in the desktop app (step 4), or `lock_test` and `rekey_test`
(see [cli.md](cli.md)). Your own recordings must be 16 kHz, 16-bit mono WAV. [cli.md](cli.md)
shows how to convert them.

## 4. The desktop app

```sh
build/bin/mondrian-desktop          # Windows: build\bin\Release\mondrian-desktop.exe
                                    # macOS:   open build/bin/Mondrian.app
```

It opens in **Simulator** mode with your default microphone and speaker. On macOS it asks
for the microphone the first time.

1. Hold the **PTT** button or the **space bar**, and talk. Your voice goes through the
   transmitter, a simulated HF channel and the receiver, and you hear the result about a
   third of a second later. Headphones avoid feedback.
2. Move **SNR** down to 0 dB, then to -5 dB, and listen to how the voice degrades. Under
   Settings > Simulated channel, try *Moderate fading* and a tuning error of 100 Hz.
3. Watch the windows:
   - the **Waterfall** shows the signal;
   - the **Constellation** shows the received points spreading as the noise rises;
   - the **Carriers** window shows fades moving across the band;
   - the **Channel** window shows the second path.
4. Enter your callsign under Settings > Station. After about 5 s of transmitting it shows up
   under **Stations heard**.

No microphone? Under Settings > What to transmit, choose *Sound file, looped*. The default is
`examples/speech.wav`.

When you are ready for a real radio, read [on_the_air.md](on_the_air.md), then switch the app
to **Radio** mode. All of the app is described in [desktop.md](desktop.md).

## Next

| To | Read |
|---|---|
| understand what happens to the speech | [how_it_works.md](how_it_works.md) |
| connect a radio and make contacts | [on_the_air.md](on_the_air.md) |
| use every feature of the app | [desktop.md](desktop.md) |
| use the command-line programs | [cli.md](cli.md) |
| put Mondrian in your own program | [library.md](library.md) |
| implement the signal yourself | [waveform.md](waveform.md) |
| see how well it works | [results.md](results.md) |

## If something goes wrong

| Problem | |
|---|---|
| `cmake` cannot find a compiler | on Windows, run it from a *Developer Command Prompt* or *Developer PowerShell*, or install the Build Tools (step 1) |
| the configure step fails downloading | it needs the internet once, for the app; `-DMONDRIAN_BUILD_APP=OFF` builds the rest offline |
| Linux: `X11/Xlib.h` or `GL/gl.h` not found | install the app packages from step 1 |
| `reference_vectors` fails | report it, with the compiler and its version: the library has been miscompiled |
| the app says the weights were not found | run it from the build folder, where `mondrian.bin` is copied next to it, or give the path under Settings > Model |
| the app says "Cannot open the microphone" | no microphone, or the system's privacy settings block it (Windows: Settings > Privacy > Microphone; macOS: System Settings > Privacy & Security > Microphone). Use a sound file instead. |
| speech is choppy | a Debug build of the app on a slow machine: build Release |
