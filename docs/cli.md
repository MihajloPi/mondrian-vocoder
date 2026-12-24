# Command-line programs

CMake builds these into `build/bin` (`build/bin/Release` with Visual Studio and Xcode), unless
`-DMONDRIAN_BUILD_TOOLS=OFF`.

| Program | |
|---|---|
| `mondrian` | transmit and receive WAV files |
| `test_mondrian` | check the library against the Python reference, and time it |
| `lock_test` | how fast and how reliably the receiver locks, on a simulated channel |
| `rekey_test` | how fast the receiver follows a new transmission |
| `latency_test` | streaming delay measurement, used by `scripts/latency.py` |
| `mondrian_example_loopback` | the library example from [library.md](library.md) |
| `mondrian-desktop --self-test` | the desktop app's engine, without a window |

## `mondrian`: files in, files out

```
mondrian tx WEIGHTS speech16k.wav modem8k.wav [CALLSIGN [GRID]]
mondrian rx WEIGHTS modem8k.wav speech16k.wav
```

### `mondrian tx`

Codes 16 kHz speech into the 8 kHz audio an SSB transmitter would send. That audio
includes the end-of-transmission marker. With a callsign (and grid), the station ID is
sent on the slow data channel.

```sh
mondrian tx weights/mondrian.bin examples/speech.wav onair.wav W1AW FN31
```

- The input must be 16 kHz, 16-bit, mono PCM WAV. Anything else is refused with the format
  it found.
- The output is 8 kHz, 16-bit, mono WAV, about half as many samples as the input, plus a
  little for the end.
- A callsign it cannot pack (`cannot encode callsign`) stops the program. Callsigns are up to
  two characters, a digit, up to three letters. The grid is 4 characters or left out.

### `mondrian rx`

Receives 8 kHz audio, from `mondrian tx` or recorded from a real receiver, and writes the
decoded 16 kHz speech.

```sh
mondrian rx weights/mondrian.bin onair.wav heard.wav
```

It prints each lock and loss, with the time and the tuning error, and at the end a summary:

```
   0.24 s  locked  offset +0.0 Hz
mean SNR while locked 22.0 dB, last offset +0.0 Hz, station W1AW FN31
```

- The output holds only what was decoded. Stretches without a signal are left out, not
  filled with silence, so it can be shorter than the input.
- The input must be 8 kHz, 16-bit, mono WAV. A recording from a radio at another rate must
  be converted first (below).
- "mean SNR while locked" is the receiver's own estimate, in 3 kHz. On a clean, noiseless
  file it reads about 22 dB; that is where the estimate tops out, not a fault.

### Converting audio

With [FFmpeg](https://ffmpeg.org):

```sh
ffmpeg -i anything.mp3 -ac 1 -ar 16000 -sample_fmt s16 speech.wav     # for mondrian tx
ffmpeg -i radio.wav    -ac 1 -ar 8000  -sample_fmt s16 modem.wav      # for mondrian rx
```

With [SoX](https://sourceforge.net/projects/sox/):

```sh
sox anything.flac -c 1 -r 16000 -b 16 speech.wav
sox radio.wav     -c 1 -r 8000  -b 16 modem.wav
```

### A round trip through a noisy channel

`mondrian tx` and `mondrian rx` have no channel in between. To hear the effect of noise on
files, add it to `onair.wav` with any audio tool, keeping the result at 8 kHz. Or use the
desktop app's simulator, which also fades the signal and detunes it.

### Exit codes

0 on success. 1 for wrong arguments, a file that cannot be read or written, a WAV in the wrong
format, weights that cannot be loaded, or a callsign that cannot be sent.

## `test_mondrian`: check the build

```
test_mondrian WEIGHTS TESTVEC_DIR
```

```sh
test_mondrian weights/mondrian.bin tests/testdata
test_mondrian weights/mondrian_lite.bin tests/testdata_lite
```

The first prints, for example:

```
encoder   match  105.7 dB   11.8x real time
decoder   match   62.5 dB   3.9x real time   (0.1 s pieces: median 94.3, worst 60.1 dB)
transmit  match  105.8 dB   (19850 samples, reference 19466)
PASS
```

It runs the encoder, the decoder and the transmitter on 2.4 s of speech (9.6 s for Mondrian Lite). It compares each
with what the Python original produced from the same input, as a signal-to-error ratio.

- **Pass thresholds:** encoder 60 dB; decoder 40 dB overall, with a median of 60 and a
  worst of 30 dB over 0.1 s pieces; transmitter 50 dB.
- **Why the decoder scores lower:** where a harmonic crosses the 7.6 kHz limit, rounding
  can switch it off one sample earlier or later. That is inaudible but costs a piece or two.
- **Speed:** "× real time" is how many times faster than real time each part ran, on one
  core, for the whole clip at once.

Each weights file has its own reference folder. `ctest` runs them as `reference_vectors` and
`reference_vectors_lite`.

| File in `tests/testdata` and `tests/testdata_lite` | |
|---|---|
| `speech.f32` | the input speech: 16 kHz, raw 32-bit float |
| `enc_out.f32` | the encoder's output for it |
| `dec_z.f32`, `dec_csi.f32` | decoder input: symbols and channel quality |
| `dec_out.f32` | the decoder's output for them |
| `tx_audio.f32` | the transmitter's output for `speech.f32` |

## `lock_test`: acquisition

```
lock_test WEIGHTS speech16k.f32 SNR DOPPLER DELAY_MS OFFSET_HZ TRIALS
```

Each trial does the following:
1. It feeds 0.3 to 1.5 s of noise alone.
2. It sends the speech through the channel simulator with the given SNR (dB in 3 kHz),
   fading (Doppler spread in Hz; 0 for none), second-path delay (ms) and tuning error (Hz).
3. It feeds 3 s of noise after the end marker.

Each trial has its own fading and noise. It reports how fast the receiver locked and whether it
locked where it should:

```sh
lock_test weights/mondrian.bin example.f32 0 1 2 -60 20
```
```
SNR   0 dB, fading 1 Hz 2 ms, offset  -60 Hz: lock after 0.19 s median, 0.77 s worst 10% | right frequency at lock  95%, 3 s later 100% | no lock 0 | locked on noise before 0, after the end 0 (of 20) | largest burst 2n + 4896
```

| Field | |
|---|---|
| lock after | time from the start of the signal to the lock: median, and the slowest 10% |
| right frequency at lock | locks within 8 Hz of the true tuning error |
| 3 s later | still locked and on frequency 3 s after the lock (needs speech at least 3.5 s long) |
| no lock | trials that never locked |
| locked on noise before, after the end | false locks on the noise before the signal, and re-locks after its end marker |
| largest burst | the most speech one call returned, beyond twice its input: shows the burst at lock |

The speech file is raw 32-bit float at 16 kHz; up to 5 s of it are used, up to 1000 trials.
`tests/testdata/speech.f32` is only 2.4 s, too short for the "3 s later" column (it then reads
0%). Make a longer one from the example (15 s; the test uses the first 5):

```sh
python -c "import wave,numpy as n; w=wave.open('examples/speech.wav'); (n.frombuffer(w.readframes(w.getnframes()),n.int16)/32768).astype(n.float32).tofile('example.f32')"
# or: sox examples/speech.wav -t f32 example.f32
```

## `rekey_test`: one transmission after another

```
rekey_test WEIGHTS speech16k.f32 SNR OFFSET_HZ END SILENT TRIALS
```

Two transmissions in a row:
1. The first lasts 1 to 1.9 s. With `END` 1 it ends with the end marker; with `END` 0 it
   is cut off.
2. A pause of 0.05 to 1.1 s follows: noise, or dead silence with `SILENT` 1.
3. Then the second transmission.

It measures how long, after the second starts, the receiver is decoding it steadily: locked,
on frequency, with a believable SNR, for 0.6 s.

```sh
rekey_test weights/mondrian.bin example.f32 10 20 0 0 20
```
```
SNR  10 dB, first over cut off          , pause noise : decoding again after 0.43 s median, 0.91 s worst 10%, 0.91 s worst | never within 4 s: 0 (of 20)
```

## `latency_test` and `scripts/latency.py`: delay

```
latency_test WEIGHTS speech16k.f32 BLOCK out.f32 counts.txt
```

It feeds speech to the transmitter, and the transmitter's output straight into the receiver, in
blocks of `BLOCK` speech samples, the way a live program would. It writes the speech that comes
out, and for every block how many samples had gone in and come out.

`scripts/latency.py` runs it and works out the delay, matching the output to the input by
content. It needs NumPy:

```sh
python scripts/latency.py weights/mondrian.bin examples/speech.wav 160 480 1920
```
```
block  30.0 ms | first speech out after 0.42 s | latency 330 ms if played without gaps (210 ms for the earliest sample of each burst) | speech arrives 1920 samples at a time | match 0.89
```

It finds `latency_test` in `build/bin` or `build/bin/Release`. Set `MONDRIAN_BIN` to the
folder if it is elsewhere.

## `mondrian_example_loopback`

```
mondrian_example_loopback WEIGHTS in.f32 out.f32
```

The library example ([`examples/loopback.c`](../examples/loopback.c)): speech through the
transmitter and straight into the receiver, in 20 ms blocks, printing the lock, the SNR once a
second, and the station at the end. Raw 32-bit float files, 16 kHz.

## `mondrian-desktop --self-test`

```
mondrian-desktop --self-test speech.wav [--weights mondrian.bin]
```

It runs the desktop app's whole audio engine without opening a window:
- the worker thread, the queues, the simulated channel (15 dB SNR, 37 Hz off tune) and the
  receiver;
- in real time, on miniaudio's silent null sound devices.

It sends the file as W1AW FN31 for 6 s and passes if the receiver locks, decodes the callsign,
and lets go after the end marker. It takes about 8 s. On Windows, run it with its output
redirected (`> result.txt`) to see what it prints, since the app has no console of its own.

## Debug output

With the environment variable `MONDRIAN_DEBUG` set, every program that uses the receiver prints
to standard error:
- each acquisition attempt, as `acq 2 q 47.26 d 0 pk 1219`: the window in frames, the peak
  over the mean (a lock needs 18, 12 or 9 for 2, 4 or 8 frames), the shift between the two
  chirps' peaks (which gives the tuning error), and where the peak is;
- each jump to a new transmission;
- each retune.

```sh
MONDRIAN_DEBUG=1 build/bin/mondrian rx weights/mondrian.bin onair.wav heard.wav
```
