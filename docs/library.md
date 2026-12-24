# Using Mondrian as a library

Everything in Mondrian (the speech encoder, the modem, the receiver, the speech decoder and
the station ID) is in one C file you can put in your own program. This page covers adding it
to a build, what each function does, how big the buffers must be, the threading and real-time
rules, and complete examples in C, C++ and Python.

- [What you get](#what-you-get)
- [Adding it to your program](#adding-it-to-your-program)
- [The ideas you need](#the-ideas-you-need)
- [A first program](#a-first-program)
- [API reference](#api-reference)
- [Buffer sizes](#buffer-sizes)
- [Threads and real time](#threads-and-real-time)
- [Transmitting, step by step](#transmitting-step-by-step)
- [Receiving, step by step](#receiving-step-by-step)
- [Switching between sending and receiving](#switching-between-sending-and-receiving)
- [Displays](#displays)
- [The network halves on their own](#the-network-halves-on-their-own)
- [Other languages](#other-languages)
- [Performance and memory](#performance-and-memory)
- [Compatibility](#compatibility)
- [Troubleshooting](#troubleshooting)

## What you get

| File | |
|---|---|
| `c/mondrian.h` | the whole API: 16 functions, a status struct, a few constants |
| `c/mondrian.c` | the implementation; the only file you compile |
| `c/rx.inc` | the receiver, included by `mondrian.c`; keep it next to it |
| `weights/mondrian.bin` | the trained networks, 15 MB; read at run time, not compiled in |
| `weights/mondrian_lite.bin` | Mondrian Lite: smaller networks for the same signal, 3.2 MB; use it in place of `mondrian.bin` |
| `c/chansim.h`, `c/chansim.c` | optional: a simulated HF channel, for tests and demos |

- **Plain C99.** It builds with GCC, Clang and MSVC, as C or from C++ (the header has
  `extern "C"`).
- **No dependencies** except the C maths library (`-lm`).
- **No allocation after opening.** All memory is taken by `mondrian_open` and given back by
  `mondrian_close`.
- **No global state.** One exception, a small table in the station ID decoder, is described
  under [threads](#threads-and-real-time).
- **No I/O.** Apart from reading the weights file, it never touches files, sound devices or
  the network. You give it samples and it gives samples back.

## Adding it to your program

### With CMake

Add this repository to yours (as a git submodule, a copy, or with `FetchContent`) and link the
target `mondrian::mondrian`:

```cmake
add_subdirectory(third_party/mondrian-vocoder)
target_link_libraries(my_program PRIVATE mondrian::mondrian)
```

or, without a copy in your tree:

```cmake
include(FetchContent)
FetchContent_Declare(mondrian
  GIT_REPOSITORY https://github.com/ibelinp/mondrian-vocoder.git
  GIT_TAG main)                         # better: a release tag or commit
FetchContent_MakeAvailable(mondrian)
target_link_libraries(my_program PRIVATE mondrian::mondrian)
```

Pulled in like this, only the library is built. The command-line tools, the tests and the
desktop app stay off, and nothing is downloaded, unless you turn them on with
`MONDRIAN_BUILD_TOOLS` or `MONDRIAN_BUILD_APP`. The include path comes with the target, so
`#include "mondrian.h"` just works. The library is compiled with full optimisation even in
your Debug builds (see below why that matters).

You still have to ship the weights. The path of the copy in the tree is
`${mondrian_SOURCE_DIR}/weights/mondrian.bin`. To copy it next to your program after
each build:

```cmake
add_custom_command(TARGET my_program POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          ${mondrian_SOURCE_DIR}/weights/mondrian.bin $<TARGET_FILE_DIR:my_program>/mondrian.bin)
```

| CMake option | Default | |
|---|---|---|
| `MONDRIAN_BUILD_TOOLS` | on when built on its own | the `mondrian` command-line tool and the test programs |
| `MONDRIAN_BUILD_APP` | on when built on its own | the desktop app (downloads GLFW, Dear ImGui, miniaudio) |
| `MONDRIAN_SHARED` | off | also a shared library, `mondrian::shared`, for other languages |

`cmake --install build` puts `mondrian.h` in `include/`, the static library in `lib/`, and
`mondrian.bin` in `share/mondrian/` (in `bin/` on Windows).

### Without CMake

Compile `c/mondrian.c` with `c/rx.inc` beside it, and link the maths library:

```sh
cc  -O3 -ffast-math -c c/mondrian.c                    # GCC, Clang, MinGW
cl  /O2 /fp:fast /c c\mondrian.c                       # MSVC
```

In an IDE project, add `mondrian.c` and `mondrian.h` to the project. Do not add `rx.inc` as
a separate source file.

**Always optimise it, in debug builds too.** Without optimisation the networks run several
times slower and may not keep up with real time. `-ffast-math` is what the reference
measurements used. The results agree with the Python original either way.

### As a shared library

`cmake -B build -DMONDRIAN_SHARED=ON` also builds `libmondrian.so` (Linux),
`libmondrian.dylib` (macOS) or `mondrian.dll` (Windows; `libmondrian.dll` with MinGW). It
exports exactly the 16 `mondrian_*` functions. By hand:

```sh
cc -O3 -ffast-math -shared -fPIC c/mondrian.c -o libmondrian.so -lm              # Linux
cc -O3 -ffast-math -dynamiclib c/mondrian.c -o libmondrian.dylib                 # macOS
```

## The ideas you need

**Two sample rates.** Speech is 16 kHz mono (`MONDRIAN_SPEECH_RATE`). The radio side, called
*modem audio* here, is 8 kHz mono (`MONDRIAN_MODEM_RATE`): plain audio of the kind an SSB
transmitter takes in and an SSB receiver puts out. Both are `float` in about ±1. If your sound
card runs at 44.1 or 48 kHz, resample to and from these rates.

**Two directions in one object.** A `mondrian_t` holds a transmitter (speech in, modem audio
out) and a receiver (modem audio in, speech out). They share the loaded weights but not their
state, so one object can send and receive. A radio does one at a time, so the usual pattern is
one object, switching between the two.

**Frames.** Speech is coded in 30 ms pieces (`MONDRIAN_SPEECH_FRAME`, 480 samples). Four of
them, plus a pilot symbol, make a 120 ms modem frame. You can feed any number of samples at a
time: the library buffers what does not fill a frame. Output comes in lumps:
- **Transmitting:** 192 modem samples per 30 ms of speech, plus a 192-sample pilot every
  fourth time.
- **Receiving:** usually 1920 speech samples (120 ms) per 120 ms of modem audio. When the
  receiver first locks it also decodes what it had buffered while searching, up to 1.2 s.

On average both directions run at exactly real time: 1 s of speech makes 1 s of modem audio
and back.

**Delay.** From speech into the transmitter to speech out of the receiver takes about 330 ms.
120 ms of that is the networks; the rest is framing. Sound cards and the radio add their own.

**The weights.** `mondrian.bin` holds both networks and the receiver's channel-smoothing
tables. `mondrian_lite.bin` (Mondrian Lite) holds a smaller pair that needs about a quarter
of the computing. Both make the same signal, in 8 or 32 bits, so the two ends may use
different files. It is read once by `mondrian_open` and expanded to 32-bit floats in
memory: about 60 MB, or 12 MB for Lite. To send with one size and receive with the other, open
both.

## A first program

Speech through the transmitter and straight into the receiver:

```c
#include "mondrian.h"

mondrian_t *m = mondrian_open("mondrian.bin");          /* NULL on failure */

float speech[320];                                       /* 20 ms at 16 kHz */
float modem[2048];                                       /* enough for 320 in, and for mondrian_tx_end */
float heard[MONDRIAN_RX_MAX_OUT(2048)];

mondrian_tx_set_id(m, "W1AW", "FN31");
mondrian_tx_reset(m);
while (get_speech(speech, 320)) {                        /* your source of 16 kHz speech */
    int n = mondrian_tx(m, speech, 320, modem);          /* n modem samples, 0 to 1184 */
    int k = mondrian_rx(m, modem, n, heard);             /* k speech samples, 0 while unlocked */
    play(heard, k);
}
int n = mondrian_tx_end(m, modem);                       /* the last frame and the end marker */
play(heard, mondrian_rx(m, modem, n, heard));

mondrian_status_t st;
mondrian_rx_status(m, &st);                              /* st.callsign is "W1AW" by now */
mondrian_close(m);
```

A complete version of this, which reads and writes files, is
[`examples/loopback.c`](../examples/loopback.c). CMake builds it as `mondrian_example_loopback`.

## API reference

All functions take the `mondrian_t *` from `mondrian_open` first. None of them blocks,
allocates, or does I/O, except `mondrian_open` and `mondrian_close`.

### Constants

| Name | Value | |
|---|---|---|
| `MONDRIAN_SPEECH_RATE` | 16000 | speech sample rate, Hz |
| `MONDRIAN_MODEM_RATE` | 8000 | modem audio sample rate, Hz |
| `MONDRIAN_SPEECH_FRAME` | 480 | speech samples per coded piece (30 ms) |
| `MONDRIAN_RX_MAX_OUT(n)` | `2*n + 19200` | room needed for `mondrian_rx`'s output when fed `n` samples |
| `MONDRIAN_CARRIERS` | 47 | OFDM carriers |
| `MONDRIAN_SCOPE_POINTS` | 188 | equalized symbols per frame (4 symbols × 47 carriers) |
| `MONDRIAN_IMPULSE_POINTS` | 64 | points of the impulse response display |
| `MONDRIAN_SEARCH_POINTS` | 240 | points of the acquisition display |
| `MONDRIAN_SEARCH_THRESHOLD` | 9.0 | the peak a lock needs on the acquisition display |
| `MONDRIAN_DATA_HIST` | 48 | soft bits kept for the slow-data display |

### Opening and closing

```c
mondrian_t *mondrian_open(const char *weights_path);
```
Reads the weights file and sets up a transmitter and a receiver, both reset. Returns `NULL`
if the file cannot be opened, is not a Mondrian model (it starts with `MDRN`; versions 2 to 5
are read), or is cut short. It takes a few hundredths of a second from a warm disk. The path
is passed to `fopen`; on Windows that means the program's code page, so give programs that
may meet non-ASCII paths a UTF-8 manifest, as the desktop app does.

```c
void mondrian_close(mondrian_t *m);
```
Frees everything. `NULL` is allowed.

### Transmitting

```c
int mondrian_tx_set_id(mondrian_t *m, const char *callsign, const char *grid);
```
Sets the station ID that the slow data channel repeats every 4.8 s for as long as the
transmission lasts. Returns 0, or -1 if the callsign cannot be packed.
- **Callsign:** up to two characters, a digit, then up to three letters, at most six in
  all. Lower case is accepted. `W1AW`, `YT1GS`, `K1ABC`, `9A1A` and `G4X` pack; `W1AW/P`,
  `1234` and `ABCDEFG` do not.
- **Grid:** the first four characters of a Maidenhead locator (`FN31`; `FN31pr` is sent as
  `FN31`). Anything else, including `""` and `NULL`, sends "no grid" without an error.
- `NULL` or `""` as the callsign switches the ID off: the slow data carriers then send idle
  bits.
- On -1 the ID is also switched off.
- The setting stays across transmissions until changed. Calling it restarts the ID block,
  so call it before `mondrian_tx_reset`, not in the middle of a transmission.

```c
void mondrian_tx_reset(mondrian_t *m);
```
Starts a new transmission: clears the encoder's memory, any half-filled speech frame, and the
frame count, so the first frame sent is an even one, as receivers expect. Call it before
every transmission.

```c
int mondrian_tx(mondrian_t *m, const float *speech, int n, float *out);
```
Takes `n` samples of 16 kHz speech (any `n`, including 0) and writes modem audio to `out`.
Returns the number of samples written, 0 to `n / 2 + 1024`.
- Whole 30 ms pieces are coded as soon as they are complete; the rest waits for the next
  call.
- The output is the audio for the radio. It peaks near 0.8 and averages about 0.35 RMS.
  Scale it to suit your sound card and the radio's input, but never clip it.
- The output has no gaps or padding: send every sample, in order, with nothing in between.

```c
int mondrian_tx_end(mondrian_t *m, float *out);
```
Ends the transmission. It codes the half-filled frame (padded with silence) and completes the
current 120 ms frame. Then it sends a closing pilot, the end marker that tells receivers to
mute at once, and the filter's tail. Writes up to 2048 samples; returns how many. **Send all
of them before un-keying**, or the last word is lost and receivers need up to half a second to
notice that the signal has gone. Call `mondrian_tx_reset` before transmitting again.

### Receiving

```c
void mondrian_rx_reset(mondrian_t *m);
```
Forgets the signal: the sample buffer, the lock, the decoder's memory and the station ID that
was decoded. Call it after transmitting and after changing frequency or band, so the receiver
does not wait for a signal that has gone.

```c
int mondrian_rx(mondrian_t *m, const float *modem, int n, float *out);
```
Takes `n` samples of 8 kHz modem audio (any `n`) and writes 16 kHz speech to `out`. Returns
the number of speech samples written.
- **While there is no signal** it returns 0. Play silence then.
- **It finds a signal by itself:** up to about ±200 Hz off tune, usually 0.2 s after the
  signal appears, and up to a second for very weak ones.
- **Level:** any input level works as long as nothing clips.
- **Burst at lock:** at the moment of lock it decodes everything it buffered while
  searching, so a single call can return up to ten frames (19200 samples). `out` must have
  room for `MONDRIAN_RX_MAX_OUT(n)`.
- **Afterwards:** speech normally comes 1920 samples (120 ms) at a time, once per 960 modem
  samples.
- **Losing the signal:** after the end marker, it stops at once. After a signal that just
  fades away, the speech turns to silence within about half a second, and the lock is given up
  after 1.5 to 2 s of nothing.
- **A new transmission:** if a different transmission (with other frame timing) replaces
  the current one without an end marker, it moves over to it in about 0.4 s.

```c
typedef struct {
    int sync;          /* 1 while locked to a signal */
    float snr_db;      /* estimated SNR in 3 kHz */
    float freq_offset; /* Hz */
    char callsign[12]; /* last decoded station ID, "" if none */
    char grid[8];
} mondrian_status_t;

void mondrian_rx_status(const mondrian_t *m, mondrian_status_t *st);
```
Fills in the receiver's state. Cheap; call it as often as you like.
- `sync`: 1 while locked.
- `snr_db`: the signal-to-noise ratio in a 3 kHz bandwidth, the measure the results pages
  use. -99 while unlocked.
  - It needs one decoded frame after the lock. If you read it at the very moment `sync`
    turns 1, it shows about -31 dB.
  - It is meant for weak signals: on a perfect, noiseless link it tops out at about 22 dB.
- `freq_offset`: how far the received signal is above where it should be, in Hz. Negative
  means below. It keeps its last value after the signal goes.
- `callsign`, `grid`: the last station ID that passed its CRC. Empty until one has been
  received (usually 4.8 s into a transmission, longer on weak signals). Kept after the
  signal goes, until `mondrian_rx_reset`.

The display calls (`mondrian_rx_scope`, `mondrian_rx_impulse`, `mondrian_rx_search`,
`mondrian_rx_data`) are under [Displays](#displays).

## Buffer sizes

| Call | Input | `out` must hold |
|---|---|---|
| `mondrian_tx(m, speech, n, out)` | `n` speech samples | `n / 2 + 1024` floats |
| `mondrian_tx_end(m, out)` | — | 2048 floats |
| `mondrian_rx(m, modem, n, out)` | `n` modem samples | `MONDRIAN_RX_MAX_OUT(n)` = `2*n + 19200` floats |
| `mondrian_rx_scope(m, iq, snr)` | — | `iq`: 2 × 188 floats; `snr`: 47 floats |
| `mondrian_rx_impulse(m, power)` | — | 64 floats |
| `mondrian_rx_search(m, ratio)` | — | 240 floats |
| `mondrian_rx_data(m, soft, n)` | — | `n` floats (at most 48 are written) |
| `mondrian_encode_frame(m, speech, sym)` | 480 speech samples | 88 floats |
| `mondrian_decode_frame(m, sym, csi, out)` | 88 + 44 floats | 480 floats |

Input and output buffers must not overlap. Feeding the receiver in pieces of a few hundred to a
few thousand samples keeps `out` small: the largest output is set by the burst at lock, not by
`n`.

## Threads and real time

**One thread per object.** Use a `mondrian_t` from one thread at a time. Two objects can be
used from two threads at once, with one exception: the receiver.

**One receiver at a time per process.** Never run `mondrian_rx` on two objects at the same
moment. The station ID decoder keeps a working table that all objects share. Two receivers
on one thread, one after the other, are fine.

**Never on the audio thread.** Do not call `mondrian_tx` or `mondrian_rx` from a sound
card's callback.
- The receiver works in lumps: about 7 ms of computing per 120 ms of signal on an Apple
  M5 Max, more on smaller machines.
- When it locks, it decodes up to ten frames in one call.
- A real-time audio callback must never wait that long.

Instead:

```mermaid
flowchart LR
    MIC([microphone<br>callback]) -- queue --> W[worker thread<br>owns mondrian_t]
    RIN([radio input<br>callback]) -- queue --> W
    W -- queue --> ROUT([radio output<br>callback])
    W -- queue --> SPK([speaker<br>callback])
```

- Each sound callback only copies samples into or out of a lock-free queue.
- A worker thread wakes every few milliseconds, takes what has arrived, calls the library,
  and queues the results.
- **Keep some speech queued ahead of the speaker** (about 100 ms), because the receiver
  hands it over 120 ms at a time.
- **Prefill the radio's output** in the same way at the start of a transmission. The stream
  to the radio may not have gaps.

The desktop app does exactly this. [`app/src/engine.cpp`](../app/src/engine.cpp) and
[`app/src/ring.h`](../app/src/ring.h) are a complete, portable implementation you can
copy: the queues, the worker, push to talk, the speaker's cushion, and the end of
transmission.

**Sound card clocks.** The receiver follows a sample clock that is off by up to ±100 ppm
(tested over a 3-minute transmission). So the radio's sound card and the speaker's need not
be the same device. Let the speaker queue drain between transmissions so any drift does not
pile up.

**Long runs on Windows.** The receiver counts samples in a `long`, which is 32 bits on
Windows. That runs out after about three days of continuous receiving. Call
`mondrian_rx_reset` now and then while there is no signal (the desktop app does it after
about a day).

## Transmitting, step by step

1. `mondrian_tx_set_id(m, call, grid)` once, or when the station changes.
2. When the operator presses PTT: key the radio, then `mondrian_tx_reset(m)`.
3. As speech arrives: `n = mondrian_tx(m, speech, count, out)`, and queue the `n` samples
   for the radio's sound card.
4. When PTT is released: `n = mondrian_tx_end(m, out)` and queue those too.
5. Wait until the sound card has **played** the queue, plus its own buffer (a few tens of
   ms). Then un-key the radio.
6. `mondrian_rx_reset(m)` before receiving again.

Speech level: aim for an ordinary voice recording. `example/speech.wav` peaks at about
-9 dBFS and averages about -27 dBFS while talking, and that is a good reference. Avoid
clipping, and turn off any automatic gain or noise suppression that changes the voice's
character.

## Receiving, step by step

1. `mondrian_rx_reset(m)` at the start and after every change of frequency.
2. Feed every sample from the radio, in order, as it comes:
   `k = mondrian_rx(m, modem, count, out)`, and queue the `k` speech samples for the
   speaker.
3. Read `mondrian_rx_status` for lock, SNR, tuning error and the station.
4. Do not drop modem audio while receiving. A gap looks like a timing jump to the receiver.

## Switching between sending and receiving

One object, half duplex:

```
receiving ──PTT pressed──► tx_reset ─► tx ... tx ─PTT released─► tx_end ─► (radio plays it) ─► rx_reset ─► receiving
```

While transmitting, keep reading the radio's input queue but throw the samples away. Feeding
your own transmission (or the receiver's silence) to the receiver only delays the lock on the
next station.

For a full-duplex test, as in a simulator, the same object can transmit and receive at once:
call `mondrian_tx` and `mondrian_rx` alternately from one thread, as
[`examples/loopback.c`](../examples/loopback.c) does.

## Displays

These calls copy out what the receiver already computed; they cost nothing extra. Call them
after `mondrian_rx`, from the same thread (or copy the results to your display thread, as the
desktop app does).

```c
int mondrian_rx_scope(const mondrian_t *m, float *iq, float *carrier_snr_db);
```
- Copies the equalized symbols of the last frame into `iq`, as 188 pairs (re, im). Symbol
  `j` (0 to 3) and carrier `k` (0 to 46) are at `iq[2*(47*j + k)]`.
- Voice carriers spread around the origin with about unit power.
- The three station ID carriers of each symbol sit near +1 or -1 on the real axis. They are
  carriers `k = 5 + 3j + 15i` for `i` = 0, 1, 2.
- `carrier_snr_db` gets the SNR of each of the 47 carriers, from the last pilot. A fade
  caused by multipath shows as a notch.
- Either pointer may be `NULL`.
- Returns 188, or 0 while unlocked (and copies nothing).

```c
int mondrian_rx_impulse(const mondrian_t *m, float *power);
```
- The channel's impulse response, as the latest pilot saw it: power at 64 delays 0.125 ms
  apart, from -1.5 ms to +6.375 ms around the receiver's timing.
- A single path is one peak near 0 ms. A second path (multipath) is a second peak at its
  delay.
- Returns 64, or 0 while unlocked. Scale it to its own maximum for display.

```c
long mondrian_rx_search(const mondrian_t *m, float *ratio);
```
- What the last search for a signal saw: the pilot correlation across one 240 ms pair of
  frames, in 240 bins of 1 ms, as a ratio to its mean.
- Noise alone gives a ragged floor. A signal gives a spike, and a lock needs one of about
  `MONDRIAN_SEARCH_THRESHOLD` (9).
- Searches run only while unlocked, every 240 ms.
- Returns how many searches have been made, so you can tell when there is a new one. The
  array always holds the latest.

```c
long mondrian_rx_data(const mondrian_t *m, float *soft, int n);
```
- The newest soft bits of the 25 bit/s slow data channel (the station ID), as received,
  before any decoding, oldest first.
- Sign: positive means a 0 was sent, negative a 1. The size is the confidence.
- Copies up to `n` of them (at most 48).
- Returns the number of bits received since the last reset, so you can tell how many are
  new (three per 120 ms frame).

## The network halves on their own

For experiments and tests, the two networks can be run without the modem:

```c
void mondrian_encode_frame(mondrian_t *m, const float *speech480, float *sym88);
int  mondrian_decode_frame(mondrian_t *m, const float *sym88, const float *csi44, float *out);
void mondrian_decoder_noise(mondrian_t *m, int on);
```

- **`mondrian_encode_frame`** turns 480 speech samples (30 ms) into the 44 complex
  values (88 floats, re/im pairs) that go on the voice carriers.
  - It shares the encoder's memory with `mondrian_tx`, so do not mix the two in one stream.
  - `mondrian_tx_reset` clears that memory.
- **`mondrian_decode_frame`** turns 44 received values and 44 channel-quality values into
  480 speech samples.
  - A quality value is `log10(SNR)` of its carrier, clamped to [-2, 4]: 4 means a perfect
    carrier, -2 one that is useless.
  - It returns 0 on the first call after a reset, while the synthesis fills up, then 480
    every time.
  - It shares the decoder's memory with `mondrian_rx`, and `mondrian_rx_reset` clears it.
- **`mondrian_decoder_noise(m, 0)`** turns off the random phases the decoder gives the
  noise in voiced sounds. That makes the output repeatable, for comparing against
  reference vectors. `mondrian_rx_reset` turns them back on.

With these you can put your own channel between the networks: scale the 44 values to unit
mean power, add noise of your own, and give the decoder the true SNR of each carrier. This is
how `c/test_mondrian.c` checks the C code against the Python original.

## Other languages

### C++

The header works from C++ as it is. A small owning wrapper:

```cpp
#include "mondrian.h"
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

class Mondrian {
public:
    explicit Mondrian(const std::string &weights) : m_(mondrian_open(weights.c_str()), mondrian_close) {
        if (!m_) throw std::runtime_error("cannot load " + weights);
    }
    void set_id(const std::string &call, const std::string &grid = "") {
        if (mondrian_tx_set_id(m_.get(), call.c_str(), grid.c_str()) != 0)
            throw std::invalid_argument("this callsign cannot be sent: " + call);
    }
    void tx_reset() { mondrian_tx_reset(m_.get()); }
    std::vector<float> tx(const float *speech, int n) {
        std::vector<float> out(n / 2 + 1024);
        out.resize(mondrian_tx(m_.get(), speech, n, out.data()));
        return out;
    }
    std::vector<float> tx_end() {
        std::vector<float> out(2048);
        out.resize(mondrian_tx_end(m_.get(), out.data()));
        return out;
    }
    void rx_reset() { mondrian_rx_reset(m_.get()); }
    std::vector<float> rx(const float *modem, int n) {
        std::vector<float> out(MONDRIAN_RX_MAX_OUT(n));
        out.resize(mondrian_rx(m_.get(), modem, n, out.data()));
        return out;
    }
    mondrian_status_t status() const {
        mondrian_status_t st;
        mondrian_rx_status(m_.get(), &st);
        return st;
    }
private:
    std::unique_ptr<mondrian_t, void (*)(mondrian_t *)> m_;
};
```

In a real-time program, keep the output vectors as members and reuse them, rather than
allocating on every call.

### Python, C#, Rust and others

Build the shared library (`-DMONDRIAN_SHARED=ON`) and call it through the language's foreign
function interface. Every argument is a pointer, an `int` or a C string, and the only struct
is `mondrian_status_t` (an `int`, two `float`s, then 12 and 8 `char`s).

[`examples/mondrian_ctypes.py`](../examples/mondrian_ctypes.py) is a complete Python wrapper
(ctypes and NumPy). It sends a WAV file through the transmitter and receiver:

```sh
cmake -B build -DMONDRIAN_SHARED=ON && cmake --build build --config Release
python examples/mondrian_ctypes.py build/lib/libmondrian.so weights/mondrian.bin example/speech.wav out.wav
# in 15.27 s, out 15.09 s, station W1AW FN31, locked at the end: False
```

Use it like this:

```python
from mondrian_ctypes import Mondrian
m = Mondrian("build/lib/libmondrian.so", "weights/mondrian.bin")
m.set_id("W1AW", "FN31"); m.tx_reset()
modem = m.tx(speech_16k_float32)      # NumPy arrays in and out
speech = m.rx(modem)
print(m.status())                     # {'sync': True, 'snr_db': 22.4, ...}
```

In C# the same functions are `[DllImport("mondrian")]` with `float[]` arguments. In Rust,
`extern "C"` declarations linked against `mondrian`. The rules on threads and buffer sizes
are the same in every language.

## Performance and memory

| | |
|---|---|
| Memory | about 67 MB per `mondrian_t` (21 MB with Mondrian Lite), most of it the weights as 32-bit floats |
| Opening | a few hundredths of a second |
| Apple M-series, one core | encoder 54× real time, decoder 17×: sending and receiving together about 8% of a core; Mondrian Lite needs about a quarter of that |
| Raspberry Pi Compute Module 5 | receiving 28% of one core, sending 9% (measured before the inner loop was made faster) |
| Per call | the transmitter codes 30 ms at a time; the receiver 120 ms (about 7 ms of computing on an M5 Max) |

`test_mondrian` prints the encoder's and decoder's speed on your machine:

```
encoder   match  105.7 dB   11.8x real time
decoder   match   62.5 dB   3.9x real time   (0.1 s pieces: median 94.3, worst 60.1 dB)
```

These figures are for a whole clip done in one go, on one core. Anything above about 2× for
the decoder leaves room for real time.

The inner loops use the compiler's vector extensions under GCC and Clang (SSE, AVX or NEON,
whatever the target allows), and a plain four-way loop elsewhere. `-march=native` can make it
faster on the machine it is built on, but then the binary will not run on older processors.

## Compatibility

- **The signal.** It is specified in [waveform.md](waveform.md).
- **Versions.** Two stations can talk when they use the same **signal number**. This
  release is **Mondrian v1.0**: signal Mondrian 1, weights 1.0 and Lite 1.0. The README's
  [Weights and compatibility](../README.md#weights-and-compatibility) section has the full table.
  - A new weights number after the point (1.1, 1.2) means a better receiver for the same
    signal: old and new still work together.
  - A new signal number means they no longer do.
  - The library's own version (0.2) says nothing about this. Library 0.1 and 0.2 both send
    Mondrian 1.
- **Which weights a file holds.** The file does not store the signal or weights number. Its
  SHA-256 identifies it, and the README lists the checksums. Programs should show the user
  the signal number. The 8-bit and 32-bit files of one version are the same model and work
  together.
- **The file format.** The weights file starts with `MDRN`, a version (2 to 5), and the
  network sizes. Version 4 stores each table as rows, columns and bits (32: floats; 8: one
  float scale per row, then signed bytes). Version 5 (Mondrian Lite) adds one number to the
  header, the decoder's width at 100 frames a second; libraries from before 23 December 2026
  refuse it. A file the library does not understand makes
  `mondrian_open` return `NULL`; it never guesses.
- **The API.** It is plain C with no version macro yet. Check the release notes when you
  update.

## Troubleshooting

| Symptom | Likely cause |
|---|---|
| `mondrian_open` returns `NULL` | wrong path, or a damaged or truncated file (`mondrian.bin` is 15,475,052 bytes, `mondrian_lite.bin` 3,180,484), or Lite weights with a library older than 23 December 2026 |
| choppy or late speech | library called from the audio callback, or built without optimisation; no cushion before the speaker |
| crash or garbage after `mondrian_rx` | `out` smaller than `MONDRIAN_RX_MAX_OUT(n)`: the burst at lock overruns it |
| the last word of a transmission is missing | `mondrian_tx_end` not called, or the radio un-keyed before its output was played |
| receiver needs a long time to lock after you transmit | `mondrian_rx_reset` not called after transmitting |
| never locks | wrong sideband (use upper), a filter narrower than 350–2650 Hz, clipping, or more than about 200 Hz off tune; see [on_the_air.md](on_the_air.md) |
| no callsign | it needs 4.8 s of signal for the first block; the sender may not have set one |
| `snr_db` reads about -31 dB | read at the moment of lock; it is ready after the first frame |

Setting the environment variable `MONDRIAN_DEBUG` makes the receiver print each acquisition
attempt (window, peak ratio, timing) and each jump and retune to standard error.
