<p align="center"><a href="https://ibelinp.github.io/mondrian-vocoder-demo/"><img src="docs/banner.png" alt="Mondrian: neural digital voice for HF radio"></a></p>

<p align="center"><img alt="MIT license" src="https://img.shields.io/badge/license-MIT-d3261d?style=flat-square&labelColor=14130f"> <img alt="Plain C99" src="https://img.shields.io/badge/plain-C99-1c4a9c?style=flat-square&labelColor=14130f"> <img alt="No dependencies" src="https://img.shields.io/badge/dependencies-none-f2c61b?style=flat-square&labelColor=14130f"> <img alt="Mondrian v1.0" src="https://img.shields.io/badge/Mondrian-v1.0-cdc9be?style=flat-square&labelColor=14130f"></p>

<p align="center"><b><a href="https://ibelinp.github.io/mondrian-vocoder-demo/">Listen</a></b> &nbsp;·&nbsp; <b><a href="https://github.com/ibelinp/mondrian-vocoder-demo/releases/latest">Mac app</a></b> &nbsp;·&nbsp; <b><a href="docs/desktop.md">Desktop app</a></b> &nbsp;·&nbsp; <b><a href="docs/getting_started.md">Get started</a></b> &nbsp;·&nbsp; <b><a href="docs/library.md">Use it in your program</a></b> &nbsp;·&nbsp; <b><a href="docs/waveform.md">The signal</a></b> &nbsp;·&nbsp; <b><a href="docs/results.md">Results</a></b></p>

<p align="center"><b>M</b>ulticarrier <b>O</b>FDM <b>N</b>eural <b>D</b>igital <b>R</b>adio with an <b>I</b>ntegrated <b>A</b>utoencoder <b>N</b>etwork</p>

<p align="center">by Pieter Ibelings</p>

Your voice goes through an ordinary SSB transmitter as a 2.4 kHz wide signal, and comes
back as clear 16 kHz speech at signal levels where SSB is mostly noise.
It is made to sound like the person talking, without the robotic, buzzy sound common in
digital vocoders.

<a href="https://ibelinp.github.io/mondrian-vocoder-demo/"><img src="docs/demo.png" alt="Spectrograms of the original, ordinary SSB and Mondrian"></a>

<p align="center"><i>The same sentence: the original, over SSB, over Mondrian. Click to hear it.</i></p>

> [!NOTE]
> Mondrian v1.0, now with Mondrian Lite. The measurements on this page come from a simulated HF channel, and there has
> been no formal listening test.

## Why it is different

| | |
|---|---|
| **No robot voice** | voiced speech is built from harmonics at exact multiples of the pitch, plus breath noise |
| **Fades gracefully** | the voice gets rougher little by little instead of cutting out all at once |
| **Tunes itself** | finds a signal up to about 200 Hz off tune, in about 0.2 s |
| **Says who is talking** | callsign and grid locator are sent along with the voice |
| **Any SSB radio** | plain audio in and out, 350 to 2650 Hz |
| **Short delay** | 330 ms from mouth to ear, plus the radio and sound card |
| **Light** | about 8% of one core of an Apple M5 Max for both directions, 67 MB of memory |
| **Or lighter** | [Mondrian Lite](#mondrian-lite-the-same-signal-on-a-small-processor): the same signal from a 3.2 MB weights file, a quarter of the work |

## How good is it?

![Speech quality against signal strength](docs/quality.png)

Higher is better. Mean of 10 speakers, simulated. SSB has the same peak power as Mondrian,
FreeDV RADE the same average power. Mondrian uses a wider signal than RADE. On the weakest
signals in moderate fading RADE V2 scores better. All the numbers, and what they do not
say, are in [docs/results.md](docs/results.md).

## How it works

```mermaid
flowchart LR
    A([Your voice]) --> B[Encoder<br>4.1 M weights] --> C[OFDM<br>47 carriers] --> D{{SSB radio<br>and the ionosphere}} --> E[Receiver<br>sync, equalizer] --> F[Decoder<br>11 M weights] --> G([Your voice again])
    style A fill:#f2c61b,stroke:#14130f,color:#14130f
    style G fill:#f2c61b,stroke:#14130f,color:#14130f
    style B fill:#1c4a9c,stroke:#14130f,color:#ffffff
    style F fill:#1c4a9c,stroke:#14130f,color:#ffffff
    style C fill:#f3efe4,stroke:#14130f,color:#14130f
    style E fill:#f3efe4,stroke:#14130f,color:#14130f
    style D fill:#d3261d,stroke:#14130f,color:#ffffff
```

There is no bitstream and no conventional speech codec. The encoder turns every 30 ms of
speech into 44 complex numbers, which go straight onto the carriers as amplitude and
phase. The decoder turns what is received back into speech. Both were trained together
through a simulated HF channel, so they learned what is worth sending and how to protect it.

- **The networks see audio, not vocoder parameters.** The encoder reads the speech
  spectrum and the decoder writes one, so there is no separate vocoder.
- **Voiced speech is built from harmonics.** The decoder works out the pitch from what
  it receives, shapes partials at exact multiples of it, and adds noise.
- **The decoder is told how good each carrier is,** so a notch from multipath counts as
  missing, not as wrong.

## How the robot voice went away

Up to step 94,000 the decoder produced the whole spectrum, magnitude and
phase, on its own. It scored below RADE (PESQ 1.62 clean) and sounded
hoarse: the pitch harmonics above about 1.5 kHz were smeared. Measuring the
pitch of its output against the original speech showed a median error of
35 cents. The encoder was not sending pitch precisely, because the training
loss barely rewarded it, so no decoder could have put the upper harmonics
in the right place.

Two changes fixed that:

1. **The decoder has to state the pitch and whether the frame is voiced,**
   and is scored on both against a reference pitch tracker during training.
   That pushes the encoder to send pitch accurately.
2. **Voiced frames are built as harmonics plus noise.** A source with
   partials at exact multiples of the pitch is shaped by the decoder, and
   the decoder's own free-running output is limited to noise in those
   frames. Unvoiced frames are made as before.

Validation speech, clean channel, same clips:

| | Original speech | Step 94,000 | Step 152,000 |
|---|---|---|---|
| Partials above the gaps between them, 1 to 3 kHz | 9.1 dB | 4.8 dB | 9.6 dB |
| Pitch of the output against the original, median error | | 35.5 cents | 10.3 cents |
| Output frames within 10 cents | | 17% | 49% |
| PESQ-WB, clean (the eight comparison clips) | | 1.62 | 2.03 |

Those steps were partway through. The published model is from step 350,000: the pitch error is
down to 8.8 cents and the PESQ up to 2.21.

## Side by side with RADE

The same six seconds of speech through Mondrian and FreeDV RADE V2, on a clean channel and at
10 dB SNR with two fading paths (1 Hz, 2 ms, "mpp10"):

![Spectrograms of the original, Mondrian and RADE V2](docs/spectrogram.png)

The systems have different delays, so the rows are not
lined up in time. Things to look for: the fine horizontal lines below 4 kHz
are the harmonics of the voice, and the dark band near 5 kHz is a gap in
this talker's original recording that a faithful system should keep.

## Mondrian Lite: the same signal on a small processor

Mondrian Lite is a second, smaller pair of networks for the same signal on the air. It is
meant for small processors. You choose the size by the weights file you load; the C library
is the same.

| Weights file | Transmitter | Receiver | File size |
|---|---|---|---|
| `weights/mondrian.bin` | 4.1 M weights | 11.0 M weights | 15 MB |
| `weights/mondrian_lite.bin` | 0.4 M weights | 2.6 M weights | 3.2 MB |

**Mix and match.** Both sizes send and receive the same signal, so any station understands any
other: a Lite station can talk to a full Mondrian station and back, with nothing to set. The
receiver decides most of the sound; the Lite transmitter costs nothing measurable.

### Quality for each pairing

![Speech quality over signal strength for each pairing](docs/lite/pesq.png)

Narrowband PESQ against the original recording, mean of 10 voices (six ham voices and four
kept out of training), the C library over a simulated HF channel. SNR in 3 kHz. Higher is better.

| Transmitter → receiver | -4 dB | 0 dB | 10 dB | 5 dB, fading 1 Hz, 2 ms | 5 dB, fading 2 Hz, 4 ms |
|---|---|---|---|---|---|
| Mondrian → Mondrian | 1.97 | 2.48 | 2.99 | 2.50 | 2.42 |
| Lite → Mondrian | 2.00 | 2.48 | 2.99 | 2.53 | 2.39 |
| Mondrian → Lite | 1.95 | 2.38 | 2.90 | 2.44 | 2.32 |
| **Lite → Lite** | 1.96 | 2.42 | 2.89 | 2.44 | 2.35 |

A Lite receiver scores about 0.1 lower on good signals and about the same on weak ones. Every
pairing locks and reads the callsign as often as Mondrian at both ends. All the numbers are in [docs/results.md](docs/results.md#mondrian-lite).

### Processing

One core of an Apple M5 Max, this C library from the command line, milliseconds of processing
per second of speech (60 s of speech):

| | Mondrian | Lite | Lite needs |
|---|---|---|---|
| Transmit | 17 | 3.8 | about 1/4 |
| Receive, searching included | 51 | 12.5 | about 1/4 |
| Memory | 70 MB | 21 MB | about 1/3 |

Listen, Mondrian or Lite at both ends:

| | Mondrian | Mondrian Lite |
|---|---|---|
| Low-voiced man, 0 dB | [WAV](docs/audio/low_voiced_man_0dB_mondrian.wav) | [WAV](docs/audio/low_voiced_man_0dB_lite.wav) |
| Low-voiced man, 5 dB, fading | [WAV](docs/audio/low_voiced_man_5dB_fading_mondrian.wav) | [WAV](docs/audio/low_voiced_man_5dB_fading_lite.wav) |
| Japanese woman, 0 dB | [WAV](docs/audio/japanese_woman_0dB_mondrian.wav) | [WAV](docs/audio/japanese_woman_0dB_lite.wav) |
| Japanese woman, 5 dB, fading | [WAV](docs/audio/japanese_woman_5dB_fading_mondrian.wav) | [WAV](docs/audio/japanese_woman_5dB_fading_lite.wav) |

Lite has been tested on the air, and it sounds great. Its speed has only been measured on an
Apple M5 Max.

## The signal

| | |
|---|---|
| Carriers | 47, spaced 50 Hz, 350 to 2650 Hz |
| Symbol | 20 ms + 4 ms cyclic prefix |
| Frame | 1 pilot symbol + 4 data symbols = 120 ms |
| Voice | 44 carriers per data symbol, for 30 ms of speech |
| Slow data | 3 carriers per data symbol, 25 bit/s: callsign and grid every 4.8 s |
| Occupied bandwidth | 2.32 kHz for 99% of the power, 2.58 kHz at -26 dB |
| Peak-to-average power | 3.2 dB |

![Frame structure](docs/frame.png)

![Transmit spectrum](docs/spectrum.png)

Peaks are shaved off before sending. They end up about 3 dB above the average, so the transmitter
puts out about half its peak power on average, where plain OFDM manages far less:

![Peak-to-average power](docs/papr.png)

The alternating pilot chirps let the receiver tell a tuning error from a
timing error: a frequency offset moves the two correlation peaks in opposite
directions. Acquisition needs no manual tuning within about +-200 Hz. The full specification is in [docs/waveform.md](docs/waveform.md).

## Inside the receiver

![Receiver scope](docs/constellation.png)

![Modem performance](docs/modem.png)

**Station ID.** 43 information bits (28-bit callsign, 15-bit grid locator), an 11-bit CRC, a
rate 1/2 constraint length 7 tail-biting convolutional code, a 12-bit sync
word, interleaved over 120 channel bits. The receiver adds up soft bits from
every repeat. In simulation the ID decodes from the first block (4.8 s) down
to -3 dB SNR and within 10 to 15 s at -6 dB.

**Delay.** Measured on the C library, the transmitter feeding the receiver directly:

| | |
|---|---|
| Codec and modem, mouth to ear | 330 ms |
| of which the model's own delay | 120 ms |
| Time for a receiver to lock onto a signal that appears in noise | 0.2 s |
| First speech out after the signal appears | 0.4 s |

The rest of the 330 ms is framing: speech is sent in 120 ms frames, and the
receiver decodes and hands over a whole frame at a time. Sound cards and the
radio's own filters come on top, typically 50 to 100 ms. Analog SSB is a few
tens of milliseconds; a mobile phone call is commonly 150 to 300 ms.

The receiver looks for a new signal every 60 ms in windows of 0.24, 0.48
and 0.96 seconds. A signal down to about -3 dB SNR is caught by the shortest
window, 0.2 s after it appears; weaker ones take up to a second. About the
first 0.12 s of speech in a transmission is not reproduced. `lock_test`
measures lock time, whether the frequency was right, and false locks before
and after a transmission.

A lock from the shortest window is checked against the long window about a
second later, which corrects the frequency if fading paths misled the first
estimate. While locked, the receiver also keeps looking for a strong signal
with different frame timing: if a transmission is cut off without its end
marker and another starts straight away, it moves to the new one in about
0.4 s (worst seen 1 s). `rekey_test` measures that.
If a transmission is cut off and nothing follows, the receiver turns the sound off
when the pilots are gone, within about half a second, instead of turning the noise into
voice-like sound.

## Use it

```c
#include "mondrian.h"

Mondrian *m = MondrianOpen("weights/mondrian.bin");

/* transmit: 16 kHz speech in, 8 kHz audio for the radio out */
MondrianTxSetId(m, "W1AW", "FN31");
n = MondrianTx(m, speech, count, modem);
n = MondrianTxEnd(m, modem);                      /* when you stop talking */

/* receive: 8 kHz audio from the radio in, 16 kHz speech out */
n = MondrianRx(m, modem, count, speech);           /* 0 while there is no signal */
MondrianRxStatus(m, &status);                     /* lock, SNR, tuning, callsign */
```

For Mondrian Lite, open `weights/mondrian_lite.bin` instead; nothing else changes.

With CMake, `add_subdirectory` this repository and link `mondrian::mondrian`. Without it,
compile `src/mondrian.c` with `-O3 -ffast-math` and link the maths library. See
[docs/library.md](docs/library.md) for the whole API, buffers, threads and examples in C, C++
and Python, and [docs/on_the_air.md](docs/on_the_air.md) for connecting a radio.
[docs/using_mondrian.md](docs/using_mondrian.md) is the short version.

Build everything with CMake 3.20 or later and any C99 compiler (GCC, Clang, MSVC):

```sh
cmake -B build
cmake --build build --config Release
ctest --test-dir build -C Release
```

The programs land in `build/bin` (`build/bin/Release` with Visual Studio). On WAV files, from
the command line:

```sh
build/bin/mondrian tx weights/mondrian.bin examples/speech.wav onair.wav W1AW FN31
build/bin/mondrian rx weights/mondrian.bin onair.wav out.wav
```

`-DMONDRIAN_BUILD_APP=OFF` builds only the library and the command-line programs, with
nothing downloaded. `make` builds the command-line programs without CMake, and
`make check` tests them.

Sending and receiving together take about 8% of one core of an Apple M5 Max, and 67 MB of
memory.

## Weights and compatibility

**Current: Mondrian v1.0** (signal Mondrian 1, weights 1.0)

| Signal | Weights | Date | File | Works with |
|---|---|---|---|---|
| Mondrian 1 | 1.0 | 19 December 2026 | [`weights/mondrian.bin`](weights/mondrian.bin), 8-bit, 15 MB | every station using Mondrian 1 |
| Mondrian 1 | Lite 1.0 | 23 December 2026 | [`weights/mondrian_lite.bin`](weights/mondrian_lite.bin), 8-bit, 3.2 MB | every station using Mondrian 1 |

Stations can talk to each other when the signal number is the same:

- **The weights number after the point** changes when the receiving side gets
  better and the signal stays the same. Old and new still work together.
- **The signal number** changes when old and new no longer understand each other.
- The version of the app or the library says nothing about this.

Programs should show the signal number to the user. The weights file does not hold
these numbers; its SHA-256 tells which one it is. The 8-bit and 32-bit files are the same
model and work together:

```
0ed4159a40a8af90926457c9a92584faaeaee7702bd1ce63cf22bf018a75a9aa  weights 1.0, 8-bit
05c24e77fc6c6387edae8264cf96dda573c697de44692781614b17af99c7767c  weights 1.0, 32-bit
95e4e54751f27fcf18aa503e65290fa2214d3f05c44efb21058c925de6a4fefc  weights Lite 1.0, 8-bit
```

The Lite file needs the library from 23 December 2026 or later; an older copy refuses to
load it. On the air, old and new stations work together.

Mondrian is still young: the signal and the weights may change, and any change that
breaks compatibility gets a new signal number.

## Hear it first

The [listening page](https://ibelinp.github.io/mondrian-vocoder-demo/) has samples and a ready-made
Mac app that sends your own voice through a simulated HF link.

## Desktop app

`mondrian-desktop` (`Mondrian.app` on macOS) runs on Windows, macOS and Linux and is built
with the rest. It has two modes:

- **Radio:** your microphone goes to the radio's sound card, and the radio's sound card goes to
  your speaker. Push to talk is a button or the space bar, and can key the radio through a
  serial port's RTS or DTR line.
- **Simulator:** your voice, or a sound file, goes through the transmitter, a simulated HF
  channel (noise, two-path fading, tuning error) and the receiver.

Its windows (waterfall, constellation, carrier SNR, channel impulse response, acquisition,
slow data, stations heard) can be docked, tabbed and rearranged. See
[docs/desktop.md](docs/desktop.md).

<details>
<summary><b>What is in this repository</b></summary>

| Path | What |
|---|---|
| `include/` | the headers: `mondrian.h` (the library), `chansim.h` (a simulated HF channel) |
| `src/` | the library (`mondrian.c`, `rx.inc`), the command-line tool, the simulated HF channel |
| `tests/` | the test programs and their reference data |
| `Makefile` | builds the tool and the tests with `make`, without CMake; `make check` runs the reference test |
| `desktop_app/` | the desktop app: Dear ImGui (docking branch) on GLFW and OpenGL, audio through miniaudio |
| `CMakeLists.txt`, `cmake/` | the build, and its tests |
| `weights/mondrian.bin` | the trained networks, 8-bit (15 MB); the 32-bit original is with the [release](https://github.com/ibelinp/mondrian-vocoder/releases/latest) |
| `weights/mondrian_lite.bin` | the smaller networks of Mondrian Lite, 8-bit (3.2 MB) |
| `docs/` | the documentation: [start here](docs/README.md), and listening samples |
| `scripts/mondrian/` | the radio signal and its receiver in Python (NumPy and PyTorch), as a reference; the speech networks are only in the C |
| `examples/` | using the library from C and from Python, and a speech file to try |
| `scripts/` | `latency.py` measures the delay of the C library |

The Mac app's source, the PyTorch networks and the code that trained them are not included.

</details>

## Credits

Mondrian combines published ideas. None of them are ours; the code and the
trained model are. It was written by Pieter Ibelings (N4IP) with Claude.

Sending speech as learned continuous values, with no bitstream, was brought to HF voice by
David Rowe (VK5DGR) and Jean-Marc Valin with the Radio Autoencoder, on the air in FreeDV
since 2024. Mondrian exists because RADE showed it works.

<details>
<summary><b>All the sources</b></summary>

**The approach.** Sending speech as learned continuous values on the
carriers, with no bitstream, was brought to HF voice by David Rowe (VK5DGR)
and Jean-Marc Valin with the Radio Autoencoder, on the air in FreeDV since
2024. Mondrian exists because RADE showed it works.

- D. Rowe and J.-M. Valin, "RADE: A Neural Codec for Transmitting Speech over
  HF Radio Channels", arXiv:2505.06671, 2025.
- E. Bourtsoulatze, D. Burth Kurka and D. Gündüz, "Deep Joint Source-Channel
  Coding for Wireless Image Transmission", IEEE Trans. Cognitive
  Communications and Networking, 5(3), 2019. Continuous channel symbols from
  a network trained through the channel, and graceful degradation.
- T. O'Shea and J. Hoydis, "An Introduction to Deep Learning for the Physical
  Layer", IEEE Trans. Cognitive Communications and Networking, 3(4), 2017.
  The link as one autoencoder.
- T. J. Goblick, "Theoretical limitations on the transmission of data from
  analog sources", IEEE Trans. Information Theory, 11(4), 1965, building on
  C. E. Shannon, 1948. Why analog values on the channel can be the right
  answer.

**The waveform.** OFDM (R. W. Chang, 1966; S. B. Weinstein and P. M. Ebert,
1971). The pilots are chirp sequences of the Zadoff-Chu family (D. C. Chu,
1972). The callsign packing is the 28-bit scheme used by FT8 (J. Taylor,
S. Franke and W. Somerville).

**The network.** ConvNeXt blocks (Z. Liu et al., 2022). The decoder's
inverse-STFT output follows Vocos (H. Siuzdak, 2023). Its voiced frames build
harmonics from the pitch and add noise, the sinusoidal and harmonic plus
noise models of speech (R. McAulay and T. Quatieri, 1986; X. Serra and
J. Smith, 1990) in the differentiable form of DDSP (J. Engel et al., 2020).
Training uses HiFi-GAN style discriminators (J. Kong et al., 2020).

**The data.** The model is trained on three public speech collections, all
CC BY 4.0: LibriSpeech (V. Panayotov et al., 2015), the CSTR VCTK Corpus
0.92 (J. Yamagishi, C. Veaux and K. MacDonald, University of Edinburgh,
2019) and FLEURS (A. Conneau et al., 2022). The recordings were converted to
16 kHz, selected, and in part altered with simulated microphones, rooms,
speech processors and noise.

</details>

## A short history

**Analog was already "no bits".** An SSB transmitter puts the speech
waveform straight on the air. Noise on the channel becomes noise in the
loudspeaker, a little or a lot, and the operator's ear does the rest. That
gradual failure is why SSB is still the reference for weak-signal voice.

**Why digital took the other road.** Shannon (1948) proved that nothing is
lost by first compressing a source to bits and then protecting the bits,
which let the two problems be solved separately and gave us vocoders and
error-correcting codes. The proof assumes unlimited delay and a channel you
know in advance. HF voice has neither, and the practical result is the
cliff: a digital voice mode is perfect until the code fails and then gives
nothing. Goblick (1965) had already shown the other side: for a Gaussian
source on a Gaussian channel, sending the plain analog value is exactly
optimal, with no coding at all. For decades that stayed a textbook case,
because nobody knew how to design such a mapping for a real source like
speech.

**Learning the mapping.** O'Shea and Hoydis (2017) proposed training a
transmitter and a receiver together as one neural network with the channel
in the middle. Farsad, Rao and Goldsmith (2018) did it for text, and
Bourtsoulatze, Kurka and Gündüz (2019) for images: pixels in, continuous
channel symbols out, trained through a simulated noisy channel. It beat
JPEG plus an ideal channel code at low SNR, and it degraded smoothly where
the digital scheme fell off the cliff. Speech versions followed (Weng and
Qin, 2021), aimed at cellular links.

**HF voice.** In parallel, neural vocoders had made low-rate speech sound
natural: WaveNet (2016), LPCNet (Valin and Skoglund, 2019), FARGAN (Valin
et al., 2024). David Rowe, who wrote Codec 2 and FreeDV, put the two
together for amateur radio. RADE's encoder takes vocoder features and
produces continuous symbols for OFDM carriers, the decoder returns the
features, and FARGAN turns them back into sound. It went on the air in
FreeDV in 2024 and was the first system of this kind in regular use on HF,
with a peak-to-average power ratio of about 4.5 dB on the air. RADE V2, released
in December 2026, narrows the signal to 820 Hz, works without pilot symbols and
brings the ratio down to 3.5 dB.

**Where Mondrian sits.** Same principle, different split. There is no
separate vocoder: the encoder sees the speech spectrum directly and the
decoder produces 16 kHz audio directly, so the link decides for itself what
about the sound is worth sending. The decoder is told nothing about speech
except one thing, that voiced sounds are harmonics of a pitch, which it
gets from a pitch-driven source as in the sinusoidal models of the 1980s.
The waveform is wider (2.3 kHz against about 2 kHz for RADE V1 and
820 Hz for V2) with chirp pilots,
which buys carriers and delay resolution at the cost of bandwidth and of the
power spent on pilots. Whether those choices are better on a real
ionosphere is still to be shown.

## Escher, its sister for VHF and UHF

[**Escher**](https://github.com/ibelinp/escher-vocoder) is based on Mondrian and does the same for FM radios: one
carrier of constant strength instead of 47 carriers. [Hear Escher](https://ibelinp.github.io/escher-vocoder-demo/).

## License

The code and the weights are MIT, see [LICENSE](LICENSE). The voice recordings in
`examples`, `tests/testdata`, `tests/testdata_lite` and `docs/audio` are [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/);
who made them and what was changed is in [examples](examples/README.md) and [docs/audio](docs/audio/README.md).
