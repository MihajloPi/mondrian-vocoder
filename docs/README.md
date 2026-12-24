# Mondrian documentation

| Page | For |
|---|---|
| [getting_started.md](getting_started.md) | building, testing, a first transmission on files, a first try of the app |
| [how_it_works.md](how_it_works.md) | the vocoder from microphone to loudspeaker: encoder, modem, receiver, decoder, station ID, delay |
| [on_the_air.md](on_the_air.md) | connecting a radio, its settings, levels, making a contact, regulations |
| [desktop.md](desktop.md) | the desktop app for Windows, macOS and Linux: every mode, window and setting |
| [cli.md](cli.md) | the command-line tool and the test programs |
| [library.md](library.md) | using Mondrian in your own program: build, API reference, buffers, threads, examples in C, C++ and Python |
| [using_mondrian.md](using_mondrian.md) | the same in one page |
| [waveform.md](waveform.md) | the signal on the air, exactly, for anyone writing their own implementation |
| [results.md](results.md) | measurements: speech quality, acquisition, delay, 8-bit weights, Mondrian Lite |

Examples are in [`../examples`](../examples): [`loopback.c`](../examples/loopback.c), a
complete C program, and [`mondrian_ctypes.py`](../examples/mondrian_ctypes.py), a Python
wrapper.

## Quick reference

| | |
|---|---|
| Speech | 16 kHz mono |
| Radio audio | 8 kHz mono, upper sideband, 350 to 2650 Hz |
| Signal | OFDM, 47 carriers 50 Hz apart, 120 ms frames |
| Delay | 330 ms mouth to ear, plus sound cards and radio |
| Lock | about 0.2 s, up to about ±200 Hz off tune |
| Station ID | callsign and 4-character grid, every 4.8 s, 25 bit/s |
| Version | Mondrian v1.0: signal Mondrian 1, weights 1.0; library 0.2 |
| Model | `weights/mondrian.bin`, 15 MB; 67 MB of memory when loaded |
| Lite | `weights/mondrian_lite.bin`, 3.2 MB; 21 MB of memory, about a quarter of the computing, same signal |
| Build | `cmake -B build && cmake --build build --config Release` |
