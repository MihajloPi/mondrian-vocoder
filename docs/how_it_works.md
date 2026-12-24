# How Mondrian works

Mondrian sends speech over an ordinary SSB radio as a 2.4 kHz wide digital signal, and turns
what is received back into 16 kHz speech. This page follows a piece of speech from the
microphone to the loudspeaker. The signal on the air is specified exactly in
[waveform.md](waveform.md), and the measurements are in [results.md](results.md).

- [The idea](#the-idea)
- [The whole chain](#the-whole-chain)
- [The encoder](#the-encoder)
- [The transmitter](#the-transmitter)
- [The signal on the air](#the-signal-on-the-air)
- [The receiver](#the-receiver)
- [The decoder](#the-decoder)
- [The station ID](#the-station-id)
- [Delay](#delay)
- [What it costs](#what-it-costs)
- [How it was trained](#how-it-was-trained)
- [Where the code is](#where-the-code-is)

## The idea

A conventional digital voice mode works in two separate steps:
1. A vocoder squeezes the speech into bits.
2. An error-correcting code protects the bits, and a modem sends them.

That works perfectly until the code fails. Then nothing comes through: the "cliff" familiar
from digital voice on HF.

Mondrian has no bits for the voice. A neural network, the **encoder**, turns every 30 ms of
speech into 44 complex numbers, which go straight onto 44 radio carriers as amplitude and
phase. On the other side, a second network, the **decoder**, turns the 44 noisy numbers it
receives back into speech.

The two networks were trained together, with a simulated HF channel between them. They
therefore learned what about the speech is worth sending and how to spread it so that noise
and fading do the least harm. When the signal gets weaker, the numbers get noisier, and the
voice gets rougher little by little instead of cutting out.

The idea of sending learned continuous values over a radio channel comes from the
Radio Autoencoder (RADE) by David Rowe and Jean-Marc Valin, in FreeDV since 2024. Mondrian
divides the work differently:
- **No separate vocoder.** The encoder reads the speech spectrum and the decoder writes one.
- **Built-in pitch.** Voiced sounds are built from harmonics at exact multiples of a pitch
  that the decoder works out.
- **A wider signal.** 2.3 kHz holds 99% of its power, against about 2 kHz for RADE V1 and
  0.82 kHz for V2.

## The whole chain

```mermaid
flowchart LR
    A([speech<br>16 kHz]) --> B[spectrum<br>every 10 ms] --> C[encoder<br>4.1 M weights] --> D[44 complex values<br>per 30 ms]
    D --> E[OFDM<br>47 carriers] --> F{{SSB radio<br>and the ionosphere}}
    F --> G[sync, channel<br>estimate, equalizer] --> H[44 values + 44<br>quality figures]
    H --> I[decoder<br>11 M weights] --> J[harmonics + noise<br>spectrum] --> K([speech<br>16 kHz])
```

| | Transmitter | Receiver |
|---|---|---|
| Input | 16 kHz speech | 8 kHz audio from an SSB receiver |
| Output | 8 kHz audio for an SSB transmitter, 350 to 2650 Hz | 16 kHz speech |
| Unit of work | 30 ms of speech → one OFDM symbol | one 120 ms frame → 120 ms of speech |

## The encoder

The encoder sees the speech as a short-time spectrum, not as vocoder parameters.

1. **Analysis.** Every 10 ms (160 samples), the last 40 ms (640 samples) are windowed
   (Hann) and transformed. That gives 321 frequency bins from 0 to 8 kHz.
2. **Features.** For each bin the encoder gets three numbers, 963 per 10 ms:
   - the log magnitude;
   - the phase advance since the previous frame, as a cosine and a sine, with the advance
     a steady tone at the bin's centre would have removed.

   The phase advance tells the network the exact frequency of each partial. That matters
   for the pitch.
3. **The network.** It is causal throughout: it never looks ahead.
   - An input layer looks at the last three feature frames and makes a 256-wide vector.
   - Four ConvNeXt blocks run at 100 frames a second. Each block mixes each channel over
     its last 7 frames, normalizes, then expands to 768, applies a GELU, and comes back to
     256, with a residual connection.
   - A layer combines three 10 ms frames into one per 30 ms.
   - Four more ConvNeXt blocks run at 33 frames a second.
   - A final layer gives 88 numbers: **44 complex values per 30 ms**.

About 4.1 million weights (0.4 million in [Mondrian Lite](#mondrian-lite)).

## The transmitter

Each 30 ms of speech becomes one OFDM data symbol of 24 ms. Four of them follow a pilot
symbol, making a 120 ms frame. So 120 ms of speech fills exactly 120 ms of air time.

For each data symbol:
1. The 44 values are scaled to unit average power, so that loud and quiet speech use the
   transmitter equally.
2. Three more carriers get the slow data: one bit each, as +1 or -1 (see
   [The station ID](#the-station-id)). Which three carriers depends on the symbol's place in
   the frame (`k = 5 + 3j + 15i`). Each bit is therefore sent four times per frame, on
   different carriers.
3. **Peak reduction:**
   - The 47 carriers are turned into a time signal at four times oversampling.
   - Its envelope is limited to 1 dB above its RMS value, keeping the phase.
   - It is transformed back, and everything outside the 47 carriers is dropped.
   - This is repeated four times.

   The peaks end up about 3 dB above the average, so the transmitter delivers about half its
   peak power on average.
4. An inverse FFT of 160 points (50 Hz carrier spacing) gives 20 ms of signal. A 4 ms
   cyclic prefix goes in front.
5. The symbol edges are tapered over 0.5 ms and overlapped with the neighbours.
6. A 71-tap band-pass filter (235 to 2765 Hz) removes what would splash outside the
   channel.
7. The real part, scaled to peak near 0.8, is the audio for the radio.

At the end of a transmission comes a closing pilot and then the **end marker**: a third chirp,
sent twice. Receivers mute at once when they see it.

## The signal on the air

| | |
|---|---|
| Carriers | 47, spaced 50 Hz, 350 to 2650 Hz audio (upper sideband) |
| Symbol | 20 ms + 4 ms cyclic prefix |
| Frame | 1 pilot + 4 data symbols = 120 ms |
| Voice | 44 carriers per data symbol: 30 ms of speech |
| Slow data | 3 carriers per data symbol: 3 bits per frame, 25 bit/s |
| Pilots | Zadoff-Chu chirps of length 47; even frames sweep up, odd frames down |
| Bandwidth | 2.32 kHz holds 99% of the power; 2.58 kHz at -26 dB |
| Peak-to-average | 3.2 dB (RF envelope) |

The pilots alternate between two chirps that sweep in opposite directions. A tuning error
moves the correlation peak of one chirp earlier and of the other later. A timing error moves
both the same way. So comparing the two separates "off frequency" from "off time", which lets
the receiver find a signal up to about ±200 Hz off tune without help.

![Frame structure](frame.png)

## The receiver

The receiver lives in `src/rx.inc`. It takes plain audio from the radio at 8 kHz, at any level
that does not clip.

### Acquisition

1. A complex band-pass filter (centred on 1500 Hz, ±1450 Hz) turns the audio into an
   analytic signal. Up to 4.8 s of it are kept.
2. **While there is no signal**, every 60 ms the receiver correlates the newest audio with
   both pilot chirps. It uses three window lengths, 0.24, 0.48 and 0.96 s.
   - The short windows find a strong signal quickly but see fewer pilots. Noise alone
     reaches higher in them, so they need a bigger peak (18 and 12 times the mean, against 9
     for the long window).
3. The shift between the two chirps' peaks gives the coarse tuning error. The cyclic prefix
   then refines it to within a few hertz. Timing is set on the **earliest** strong path, so
   multipath does not put the window late.
4. Both pilots must be present. A signal that has only just started, or the tail of one,
   gives no lock.
5. **A lock from a short window is checked** against the long window about a second later.
   If fading paths misled the first estimate, the long window's frequency wins.

### Tracking, frame by frame

For each 120 ms frame:

1. **Channel estimate.** At each pilot, every carrier's received value is compared with the
   known chirp. That gives the channel at that carrier.
   - The estimates are smoothed across carriers with one of four filters, picked by the
     current SNR (below 4, 12 and 21 dB, and above).
   - What the smoothing cannot explain is taken as noise.
2. **Interpolation.** The channel for each data symbol is interpolated between the pilots
   before and after it, with the common phase drift between them taken out.
3. **Equalization.** Each carrier is divided by its channel estimate in the MMSE way, so a
   carrier in a deep fade is turned down rather than blown up. The decoder gets each voice
   carrier's equalized value and `log10` of that carrier's SNR. A notch from multipath is
   therefore treated as *missing*, not as *wrong*.
4. **Frequency** follows three loops:
   - the phase drift from pilot to pilot (fine, ±4 Hz);
   - the cyclic prefix (±25 Hz), which catches someone turning the dial;
   - a comparison of the two chirps' delay profiles, which catches a whole-carrier error.
5. **Timing** follows the delay profile. The window moves by one sample when the paths
   drift, and steps back if a weaker earlier path appears.
6. **End.**
   - Two end-marker symbols: the receiver mutes at once.
   - The pilots are gone, but no end marker came: the sound fades out over 10 ms, after one
     pilot if the signal was strong, two if it was fair, three (about 0.4 s) if it was weak.
     This keeps the decoder from turning noise into voice-like sound. The lock stays, as it
     may be only a fade, and the sound returns with the signal.
   - 12 frames (about 1.5 s) with the SNR below -7 dB, or 16 frames without pilots: it gives
     up the lock.
7. **A new transmission.** While locked, the short window keeps looking for a strong signal
   with other frame timing. Seen twice running, that is a new transmission (the old one was
   cut off without its end marker), and the receiver moves to it.

The SNR the receiver reports is measured on the pilots and expressed in a 3 kHz bandwidth, the
way SSB signal reports are usually meant.

## The decoder

The decoder gets, every 30 ms, 44 equalized complex values and 44 channel-quality figures.

1. **The network.** It is causal, like the encoder.
   - An input layer looks at the last three such frames and makes a 384-wide vector.
   - Three ConvNeXt blocks run at 33 frames a second.
   - Each frame is then split into three 10 ms frames, which go through eight more blocks.
   - Four outputs ("heads") follow, for every 10 ms:
     - a spectrum (magnitude and phase, 321 bins);
     - a voicing decision;
     - pitch scores in 181 classes, 20 cents apart, from 55 to 440 Hz;
     - a second spectrum that acts as a filter.
2. **Unvoiced frames** (breath, "s", "f", silence) are made from the first spectrum alone.
3. **Voiced frames** are built as harmonics plus noise:
   - The pitch is read from the scores: the best class, refined by its neighbours.
   - A source of partials at exact multiples of that pitch, up to 7.6 kHz, gliding smoothly
     from the previous frame's pitch, is shaped by the filter head.
   - The first spectrum is added with random phases, so it contributes only noise
     (breathiness).

   Because the harmonics sit exactly on multiples of the pitch, voiced speech has none of the
   smeared, robotic upper harmonics an unconstrained network tends to make.
4. **Synthesis.** Each 10 ms spectrum is transformed back (640 points, Hann window) and
   overlap-added into 16 kHz speech.

About 11 million weights (2.6 million in [Mondrian Lite](#mondrian-lite)). In the clean-channel tests, the pitch of the output is within a
median of 8.8 cents of the original.

## The station ID

Three bits per frame (25 bit/s) carry the sender's callsign and grid locator, repeated every
4.8 s for the whole transmission.

| Step | |
|---|---|
| Information | 28-bit callsign (the FT8 packing: up to two characters, a digit, up to three letters) + 15-bit 4-character grid = 43 bits |
| CRC | 11 bits |
| Code | rate 1/2, constraint length 7, tail-biting convolutional code: 108 bits |
| Sync | 12-bit sync word: 120 bits |
| Interleaver | bit `i` goes to position `49 i mod 120`, so a fade is spread over the block |

The receiver adds up the soft bits from every repeat it hears. Every 1.2 s it finds the block
boundary with the sync word and decodes with a Viterbi decoder, accepting the result only when
the CRC matches.

Because repeats add up, the ID keeps coming through below the point where the voice is
usable:
- the first block (4.8 s) decodes down to -3 dB SNR;
- at -6 dB with fading, it takes 10 to 15 s.

## Delay

| | |
|---|---|
| Mouth to ear, codec and modem | 330 ms |
| of which the networks' own delay | 120 ms |
| Lock onto a signal that appears in noise | 0.2 s (down to about -3 dB SNR) |
| First speech out after the signal appears | 0.4 s |
| Speech lost at the start of a transmission | about 0.12 s |

The rest of the 330 ms is framing:
- the transmitter needs a whole 30 ms piece before it can code it;
- the receiver decodes a whole 120 ms frame once the pilot after it has arrived, and hands
  over all 120 ms at once.

The sound cards and the radio's filters come on top, typically 50 to 100 ms. For comparison,
analog SSB has a few tens of milliseconds and a mobile phone call commonly 150 to 300 ms.

## What it costs

| | |
|---|---|
| Weights | 15.1 M parameters: 15 MB in 8 bits on disk, 60 MB as 32-bit floats in memory |
| Memory | 67 MB for a transmitter and a receiver |
| Processor, Apple M-series | encoder 54× real time, decoder 17×: about 8% of one core for both directions |
| Processor, Raspberry Pi CM5 | receiving 28% of one core, sending 9% (before the inner loop was made faster) |

## Mondrian Lite

`weights/mondrian_lite.bin` holds a second, smaller pair of networks for the same signal. The
modem, the receiver and the station ID are the same code, so any mix of the two sizes works
together. The networks have the same structure with narrower layers (the encoder is 64 wide
instead of 256; the decoder 256 at 33 frames a second and 128 at 100, instead of 384), and the
decoder has two blocks fewer.

| | Mondrian | Lite |
|---|---|---|
| Weights, transmitter / receiver | 4.1 M / 11.0 M | 0.4 M / 2.6 M |
| File, 8-bit | 15 MB | 3.2 MB |
| Memory | 67 MB | 21 MB |
| Encoder / decoder, AMD Ryzen 5 2600 (2018), Clang | about 13× / 4.7× real time | about 110× / 24× real time |

The quality of each pairing is in [results.md](results.md#mondrian-lite).

## How it was trained

The encoder and decoder were trained together, through a simulated HF channel: noise,
fading, and the transmitter's peak reduction, with its clip level varied from 1 to 6 dB, so
receivers do not need to know it.

The training used HiFi-GAN style discriminators. After step 94,000 two changes were made:
- the decoder had to state the pitch and whether each frame is voiced, and was scored on
  both against a reference pitch tracker;
- voiced frames were built from harmonics plus noise.

That pushed the encoder to send the pitch accurately, and the robot voice went away. The
README tells that story with the measurements.

The data is three public speech collections, all CC BY 4.0: LibriSpeech, VCTK and FLEURS.
They were converted to 16 kHz and in part altered with simulated microphones, rooms, speech
processors and noise. The published model is from step 350,000. The training code and the
PyTorch networks are not in this repository.

## Where the code is

| | |
|---|---|
| `src/mondrian.c` | numerology, FFT, the network layers, encoder, decoder, harmonic source, station ID packing, transmitter, loading the weights |
| `src/rx.inc` | acquisition, tracking, equalizer, end marker, station ID decoding, the display data |
| `src/chansim.c` | the HF channel simulator used by the tests and the desktop app (not part of the codec) |
| `scripts/mondrian/waveform.py`, `modem.py`, `ident.py` | the signal and its receiver in Python (NumPy and PyTorch), as a reference; the speech networks are only in the C |
| `docs/waveform.md` | the signal, normatively |
