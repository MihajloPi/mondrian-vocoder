# Results

Everything measured here comes from a channel simulator, and none of it replaces listening.

## Speech quality

![Speech quality against signal strength](quality.png)

Mean PESQ of 10 speakers. The first four columns are narrowband PESQ, so that SSB is not
marked down for its 3 kHz audio; the last three are wideband PESQ. SNR is in 3 kHz.

### Noise only

| SNR, dB | Mondrian | RADE V1 | RADE V2 | SSB | Mondrian, wide | RADE V1, wide | RADE V2, wide |
|---|---|---|---|---|---|---|---|
| -6 | 1.66 | 1.34 | 1.62 | 1.27 | 1.22 | 1.16 | 1.23 |
| -4 | 2.00 | 1.68 | 1.85 | 1.64 | 1.41 | 1.28 | 1.34 |
| -2 | 2.26 | 2.01 | 2.00 | 1.28 | 1.58 | 1.41 | 1.43 |
| 0 | 2.52 | 2.17 | 2.26 | 1.27 | 1.77 | 1.53 | 1.60 |
| 2 | 2.68 | 2.33 | 2.46 | 1.33 | 1.89 | 1.63 | 1.76 |
| 5 | 2.85 | 2.50 | 2.63 | 1.44 | 2.04 | 1.75 | 1.83 |
| 10 | 3.00 | 2.62 | 2.74 | 1.67 | 2.20 | 1.81 | 1.94 |
| 15 | 3.11 | 2.63 | 2.80 | 1.89 | 2.30 | 1.83 | 1.98 |
| 20 | 3.10 | 2.65 | 2.80 | 2.10 | 2.28 | 1.84 | 2.00 |
| 25 | 3.10 | 2.64 | 2.81 | 2.17 | 2.26 | 1.84 | 2.00 |
| 30 | 3.07 | 2.66 | 2.81 | 2.30 | 2.28 | 1.85 | 1.98 |
| 40 | 3.09 | 2.65 | 2.82 | 3.07 | 2.30 | 1.85 | 1.98 |

### Moderate fading: 1 Hz, two paths 2 ms apart

| SNR, dB | Mondrian | RADE V1 | RADE V2 | SSB | Mondrian, wide | RADE V1, wide | RADE V2, wide |
|---|---|---|---|---|---|---|---|
| -6 | 1.22 | 1.05 | 1.23 | 1.33 | 1.07 | 1.04 | 1.15 |
| -4 | 1.41 | 1.24 | 1.58 | 1.34 | 1.15 | 1.10 | 1.24 |
| -2 | 1.73 | 1.47 | 1.73 | 1.35 | 1.28 | 1.29 | 1.27 |
| 0 | 2.02 | 1.63 | 1.88 | 1.35 | 1.43 | 1.30 | 1.36 |
| 2 | 2.26 | 1.94 | 2.08 | 1.27 | 1.59 | 1.38 | 1.48 |
| 5 | 2.57 | 2.25 | 2.30 | 1.38 | 1.81 | 1.56 | 1.63 |
| 10 | 2.82 | 2.48 | 2.50 | 1.47 | 2.01 | 1.68 | 1.77 |
| 15 | 2.96 | 2.51 | 2.61 | 1.60 | 2.15 | 1.74 | 1.86 |
| 20 | 2.99 | 2.56 | 2.62 | 1.72 | 2.25 | 1.76 | 1.85 |
| 25 | 3.01 | 2.62 | 2.63 | 1.82 | 2.21 | 1.82 | 1.86 |
| 30 | 3.01 | 2.54 | 2.64 | 2.03 | 2.24 | 1.77 | 1.85 |
| 40 | 2.99 | 2.54 | 2.67 | 2.61 | 2.22 | 1.77 | 1.87 |

### Fast fading: 2 Hz, two paths 4 ms apart

| SNR, dB | Mondrian | RADE V1 | RADE V2 | SSB | Mondrian, wide | RADE V1, wide | RADE V2, wide |
|---|---|---|---|---|---|---|---|
| -6 | 1.13 | 1.04 | 1.07 | 1.27 | 1.05 | 1.03 | 1.05 |
| -4 | 1.32 | 1.22 | 1.27 | 1.29 | 1.14 | 1.13 | 1.14 |
| -2 | 1.62 | 1.30 | 1.23 | 1.26 | 1.24 | 1.20 | 1.09 |
| 0 | 1.84 | 1.43 | 1.23 | 1.31 | 1.33 | 1.20 | 1.08 |
| 2 | 2.07 | 1.61 | 1.23 | 1.30 | 1.46 | 1.26 | 1.07 |
| 5 | 2.39 | 1.77 | 1.26 | 1.34 | 1.64 | 1.31 | 1.08 |
| 10 | 2.66 | 1.93 | 1.26 | 1.47 | 1.85 | 1.43 | 1.08 |
| 15 | 2.79 | 2.15 | 1.25 | 1.61 | 1.93 | 1.47 | 1.07 |
| 20 | 2.82 | 2.14 | 1.24 | 1.75 | 1.98 | 1.48 | 1.08 |
| 25 | 2.81 | 2.14 | 1.24 | 1.82 | 1.99 | 1.50 | 1.08 |
| 30 | 2.83 | 2.14 | 1.23 | 2.03 | 2.03 | 1.49 | 1.08 |
| 40 | 2.85 | 2.16 | 1.23 | 2.62 | 2.02 | 1.49 | 1.07 |

**How it was measured.** The same speech, noise and fading for all. SSB has the same peak
power as Mondrian and was tried with and without a speech processor; the better one
counted. RADE has the same average power as Mondrian and is run from its C version,
[rade_c](https://github.com/freedv/rade_c).

**What it says**

- From about 0 dB SNR up Mondrian scores ahead of RADE V1 and V2. The lead is largest in
  the fast fading test. That comes from its long path delay (4 ms), not from the speed of the fading: see
  [Path delay](#path-delay).
- On the weakest signals in moderate fading, at -4 dB and below, RADE V2 scores better.
- For a score of 2.0, SSB needs 18 dB SNR and Mondrian -4 dB. With moderate fading it is 29 against 0 dB.

**What it does not say**

- A score is not the same as being understood. PESQ is hard on noise, and a practised
  operator copies SSB well below these levels. Scores below about 1.6 all mean mostly
  noise or broken speech.
- On very strong, steady signals (40 dB) plain SSB scores the same as Mondrian.
- PESQ was made for conventional codecs and is a rough guide for neural ones.
- The systems do not use the same bandwidth: Mondrian takes 2.3 kHz, RADE V1 about 2 kHz
  and V2 0.82 kHz (99% of the power; the RADE figures are from its own documents). RADE V2 was
  released in December 2026; these tests used its C code
  of December 1 (`79e3374`).

### Path delay

Two fading paths at 40 dB SNR, so almost no noise. Mean narrowband PESQ of six ham voices, simulated.

| Fading | Delay between paths | Mondrian | RADE V1 | RADE V2 |
|---|---|---|---|---|
| 1 Hz | 2 ms | 2.88 | 2.48 | 2.39 |
| 1 Hz | 3 ms | 2.84 | 2.37 | 1.60 |
| 1 Hz | 4 ms | 2.77 | 1.78 | 1.22 |
| 2 Hz | 2 ms | 2.74 | 2.51 | 2.50 |
| 2 Hz | 3 ms | 2.75 | 2.25 | 1.56 |
| 2 Hz | 4 ms | 2.66 | 1.59 | 1.19 |

All three have a guard interval of 4 ms, so 4 ms is the limit for each of them.

## Modem and library

| Check | Result |
|---|---|
| C library against the Python reference | encoder and transmitter agree to better than 105 dB; decoder: median 100 dB over 0.1 s pieces, worst piece 43 dB, 47 dB overall (a harmonic crossing the 7600 Hz limit switches off one sample earlier or later, depending on rounding) |
| Acquisition | locks 0.2 s after the signal starts down to -3 dB SNR, 0.4 s at -5 dB (medians); tuning error up to +-225 Hz with noise only (10 and -3 dB SNR), before any loss from the radio's filter |
| False lock | none in 30 s of noise |
| SNR readout | 10.4 / 3.8 / 0.9 / -2.0 dB for true 10 / 3 / 0 / -3 dB |
| Sound card clock error | +-100 ppm held for a 3 minute transmission |
| Retuning while receiving | steps of 5 to 70 Hz mid-transmission: back on frequency in about 0.5 s (small steps) to 1.5 s (30 Hz and more) |
| End of transmission | receiver mutes on the end marker |
| Station ID | first block (4.8 s) down to -3 dB SNR; 10 to 15 s at -6 dB with fading; no false decodes seen |
| CPU | plain C on one Apple M-series core: encoder 54x real time, decoder 17x, so about 8% of a core for both plus a little for the modem. Raspberry Pi Compute Module 5, before the inner loop was made faster: receiving took 28% of one core, sending 9% |
| Weights | 15.1 M parameters, 15 MB in 8 bits (60 MB in 32) |

![Modem performance](modem.png)

![Peak-to-average power](papr.png)

## Delay

Speech in to speech out, the transmitter feeding the receiver directly (`tools/latency.py`):

| | |
|---|---|
| Mouth to ear | 330 ms |
| of which the networks' own delay | 120 ms |
| Lock onto a signal that appears in noise | 0.2 s |
| First speech out after the signal appears | 0.4 s |

Sound cards and the radio's filters come on top. Down to about -3 dB SNR a signal is found
0.2 s after it appears; weaker ones take up to a second. About the first 0.12 s of
speech in a transmission is lost.

## 8-bit weights

The published weights are rounded to 8 bits. Wideband PESQ, mean of 4 voices and 3 runs each; the
columns say which weights the transmitter and the receiver used:

| | 32 to 32 | 8 to 8 | 8 to 32 | 32 to 8 |
|---|---|---|---|---|
| Nearly no noise, 40 dB | 2.53 | 2.53 | 2.56 | 2.56 |
| Noise, 10 dB SNR | 2.41 | 2.43 | 2.42 | 2.44 |
| Noise, 0 dB | 1.92 | 1.92 | 1.92 | 1.89 |
| Moderate fading, 5 dB | 1.99 | 2.00 | 2.01 | 1.99 |
| Fast fading, 10 dB | 2.07 | 2.08 | 2.07 | 2.07 |

The differences are too small to mean anything. All other measurements on this page were made with
the 32-bit weights.

## An earlier test, with a second measure

Eight other clips (six ham voices, two others), 10 s each, all with 20 Hz tuning error. The
log-mel distance says how far the spectrum is from the original: lower is better. PESQ here is
wideband. awgnN is white noise at N dB SNR, mppN two fading paths (1 Hz, 2 ms apart), mpd 2 Hz
and 4 ms. This test stops at -2 dB; the one above goes lower, where RADE V2 does better in fading.

| Condition | Mondrian | RADE V1 | RADE V2 |
|---|---|---|---|
| **log-mel distance, dB** | | | |
| clean | 3.14 | 4.46 | 4.34 |
| awgn15 | 3.19 | 4.47 | 4.37 |
| awgn10 | 3.29 | 4.52 | 4.49 |
| awgn5 | 3.58 | 4.62 | 4.56 |
| awgn2 | 3.88 | 4.77 | 4.85 |
| awgn0 | 4.20 | 4.93 | 4.97 |
| awgn-2 | 4.63 | 6.03 | 5.37 |
| mpp15 | 3.35 | 4.52 | 4.63 |
| mpp10 | 3.57 | 4.60 | 4.63 |
| mpp5 | 4.01 | 5.69 | 4.94 |
| mpp2 | 4.45 | 7.47 | 5.28 |
| mpd10 | 3.76 | 8.08 | 9.53 |
| **PESQ-WB** | | | |
| clean | 2.21 | 1.81 | 1.89 |
| awgn15 | 2.14 | 1.80 | 1.90 |
| awgn10 | 2.06 | 1.77 | 1.84 |
| awgn5 | 1.95 | 1.72 | 1.77 |
| awgn2 | 1.86 | 1.63 | 1.63 |
| awgn0 | 1.74 | 1.55 | 1.55 |
| awgn-2 | 1.58 | 1.45 | 1.42 |
| mpp15 | 2.05 | 1.77 | 1.76 |
| mpp10 | 1.98 | 1.70 | 1.73 |
| mpp5 | 1.77 | 1.54 | 1.59 |
| mpp2 | 1.59 | 1.41 | 1.44 |
| mpd10 | 1.84 | 1.38 | 1.07 |
| **PAPR, dB (99.9%)** | 3.03 | 3.19 | 3.07 |

## Mondrian Lite

![Speech quality over signal strength for each pairing](lite/pesq.png)

Mondrian Lite (`weights/mondrian_lite.bin`) at either end. Mean PESQ of 10 voices (six ham voices
and four kept out of training), narrowband / wideband, the 8-bit weights in the C library, over the
simulated channel in `c/chansim.c`. SNR is in 3 kHz. The columns say which weights the transmitter
and the receiver used. These runs use their own channel draws, so they differ a little from the
tables above.

### Noise only

| SNR, dB | Mondrian → Mondrian | Lite → Mondrian | Mondrian → Lite | Lite → Lite |
|---|---|---|---|---|
| -6 | 1.36 / 1.16 | 1.38 / 1.16 | 1.35 / 1.15 | 1.35 / 1.15 |
| -4 | 1.97 / 1.38 | 2.00 / 1.39 | 1.95 / 1.36 | 1.96 / 1.35 |
| -2 | 2.24 / 1.56 | 2.27 / 1.59 | 2.20 / 1.53 | 2.20 / 1.52 |
| 0 | 2.48 / 1.72 | 2.48 / 1.72 | 2.38 / 1.65 | 2.42 / 1.66 |
| 2 | 2.65 / 1.86 | 2.68 / 1.85 | 2.55 / 1.77 | 2.59 / 1.79 |
| 5 | 2.84 / 2.00 | 2.85 / 2.03 | 2.72 / 1.89 | 2.73 / 1.89 |
| 10 | 2.99 / 2.13 | 2.99 / 2.15 | 2.90 / 2.00 | 2.89 / 2.01 |
| 15 | 3.07 / 2.24 | 3.10 / 2.23 | 2.92 / 2.08 | 2.93 / 2.09 |
| 20 | 3.03 / 2.27 | 3.09 / 2.22 | 2.97 / 2.10 | 2.95 / 2.11 |

### Moderate fading: 1 Hz, two paths 2 ms apart

| SNR, dB | Mondrian → Mondrian | Lite → Mondrian | Mondrian → Lite | Lite → Lite |
|---|---|---|---|---|
| -6 | 1.10 / 1.06 | 1.09 / 1.06 | 1.09 / 1.06 | 1.10 / 1.06 |
| -4 | 1.24 / 1.10 | 1.27 / 1.11 | 1.23 / 1.11 | 1.23 / 1.10 |
| -2 | 1.51 / 1.22 | 1.51 / 1.21 | 1.52 / 1.21 | 1.49 / 1.22 |
| 0 | 1.92 / 1.38 | 1.93 / 1.39 | 1.87 / 1.36 | 1.87 / 1.36 |
| 2 | 2.22 / 1.53 | 2.21 / 1.54 | 2.14 / 1.48 | 2.14 / 1.48 |
| 5 | 2.50 / 1.71 | 2.53 / 1.74 | 2.44 / 1.66 | 2.44 / 1.68 |
| 10 | 2.81 / 1.95 | 2.82 / 1.95 | 2.70 / 1.86 | 2.72 / 1.87 |
| 15 | 2.92 / 2.06 | 2.93 / 2.09 | 2.82 / 1.97 | 2.81 / 2.00 |
| 20 | 2.98 / 2.16 | 2.96 / 2.15 | 2.85 / 2.01 | 2.88 / 2.02 |

### Fast fading: 2 Hz, two paths 4 ms apart

| SNR, dB | Mondrian → Mondrian | Lite → Mondrian | Mondrian → Lite | Lite → Lite |
|---|---|---|---|---|
| -6 | 1.08 / 1.05 | 1.08 / 1.06 | 1.07 / 1.03 | 1.09 / 1.05 |
| -4 | 1.23 / 1.10 | 1.23 / 1.10 | 1.24 / 1.10 | 1.22 / 1.09 |
| -2 | 1.49 / 1.19 | 1.50 / 1.20 | 1.47 / 1.18 | 1.50 / 1.19 |
| 0 | 1.71 / 1.29 | 1.75 / 1.28 | 1.68 / 1.26 | 1.70 / 1.28 |
| 2 | 1.99 / 1.42 | 2.04 / 1.46 | 1.91 / 1.38 | 2.01 / 1.41 |
| 5 | 2.42 / 1.70 | 2.39 / 1.70 | 2.32 / 1.60 | 2.35 / 1.62 |
| 10 | 2.70 / 1.90 | 2.68 / 1.88 | 2.58 / 1.77 | 2.57 / 1.77 |
| 15 | 2.79 / 1.97 | 2.81 / 1.98 | 2.69 / 1.85 | 2.70 / 1.85 |
| 20 | 2.87 / 2.06 | 2.85 / 2.02 | 2.73 / 1.88 | 2.75 / 1.88 |

Every pairing locked and read the callsign as often as Mondrian at both ends (12 clips, 5 conditions). Lite has been tested on the air and sounds great; its speed has not been
measured on any processor
but an Apple M5 Max.

## Not done yet

- Measurements on the air.
- Listening tests.
- Windows and Linux apps. The library itself is plain C.
