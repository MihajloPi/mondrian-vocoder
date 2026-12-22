# Mondrian waveform specification (draft 1)

This describes the signal on the air. Everything here is fixed by the
transmitter and can be implemented without the neural networks; the voice
carriers hold continuous values produced by the encoder network, which is
defined by the weights file. The reference code is `scripts/mondrian/waveform.py`,
`scripts/mondrian/modem.py`, `scripts/mondrian/ident.py` and `src/mondrian.c`.

## Numerology

Modem sample rate 8000 Hz. The transmitter produces a complex baseband
signal; the audio fed to an SSB (USB) transmitter is its real part.

| Quantity | Value |
|---|---|
| FFT size | 160 (carrier spacing 50 Hz) |
| Cyclic prefix | 32 samples (4 ms) |
| Symbol | 192 samples (24 ms) |
| Carriers | 47, FFT bins 7 to 53 (350 to 2650 Hz), numbered k = 0..46 |
| Frame | 5 symbols (120 ms): 1 pilot, then data symbols j = 0..3 |

## Pilot symbol

A Zadoff-Chu sequence of length 47:

    p_r[k] = exp(-i * pi * r * k * (k + 1) / 47),   k = 0..46

Frames are counted from 0 at the start of a transmission. Even frames use
root r = +1, odd frames use r = -1. A transmission ends with one more pilot
(continuing the alternation) followed by the end marker: the r = 2 sequence
sent as two symbols.

## Data symbol

Data symbol j of a frame carries three slow-data carriers and 44 voice
carriers.

- Slow-data carriers: k = 5 + 3j + 15i for i = 0, 1, 2. Carrier i of symbol
  j carries bit (i + j) mod 3 of the frame's three bits, as +1 or -1 (real).
  Each bit is therefore sent four times per frame, on different carriers
  and symbols.
- Voice carriers: the remaining 44 carriers in increasing k, holding the 44
  complex numbers of one encoder output vector (one per 30 ms of speech; the
  encoder emits 88 reals, taken as 44 real/imaginary pairs). The 44 values
  are scaled to unit mean power before the slow-data carriers are inserted.

## Peak reduction

Each data symbol is scaled to unit mean power per carrier, then, four times:
compute the time signal at 4x oversampling (640-point inverse FFT), limit
its magnitude to A times the RMS value keeping the phase, transform back and
keep only the 47 carriers. A = 1 dB in the default mode. Pilots and the end
marker are not processed (they already have constant envelope in frequency
and low peaks in time).

Receivers do not need to know A. The decoder network is trained with A
between 1 and 6 dB.

## Time signal

For each symbol: 160-point inverse FFT with the carriers in bins 7..53,
scaled to unit RMS; prepend the last 32 samples; append the first 4 samples;
apply a raised-cosine ramp over the first 4 and last 4 samples; overlap the
4-sample tails of consecutive symbols. The stream then passes a 71-tap
linear-phase band-pass filter (Kaiser window, beta 2.4, edges 235 and
2765 Hz).

Measured: 2.58 kHz occupied bandwidth at -26 dB, 2.32 kHz for 99% of the
power, 3.2 dB peak-to-average power (0.1% exceedance).

## Slow data: station ID

Three bits per frame, 25 bit/s. A block is 120 bits (40 frames, 4.8 s) and
repeats for the whole transmission, starting at frame 0. When no ID is set
all bits are +1.

1. Information, 43 bits, most significant bit first: callsign (28 bits),
   grid (15 bits).
   - Callsign: six characters c0..c5, right-aligned so that c2 is the digit;
     n = ((((i0*36 + i1)*10 + i2)*27 + i3)*27 + i4)*27 + i5 with alphabets
     c0: space,0-9,A-Z; c1: 0-9,A-Z; c2: 0-9; c3..c5: space,A-Z.
   - Grid "AB12": n = ((A*18) + B)*100 + 12 with A, B = 0..17; 32400 = none.
2. CRC, 11 bits: polynomial x^11 + x^9 + x^8 + x^7 + x^2 + 1 (0x385 without
   the top bit), initial value 0, result XORed with 0x5A5.
3. The 54 bits pass a rate 1/2, constraint length 7 convolutional encoder
   (polynomials 133 and 171 octal), tail-biting: the encoder starts in the
   state given by the last 6 bits. 108 coded bits.
4. Prepend the sync word 1 1 1 0 0 0 1 0 0 1 0 1. 120 bits c[0..119].
5. Interleave: transmitted bit number (49 * i) mod 120 is c[i].
6. Bit 0 is sent as +1, bit 1 as -1. Transmitted bits 3f, 3f+1, 3f+2 go in
   frame f of the block.

A receiver finds the block boundary by correlating with the sync word at
each of the 40 possible frame positions, adds soft bits over repeats, and
accepts a block only when the CRC matches.

## What a receiver has to do

Not normative, but this is what the reference receiver does: correlate with
both pilot chirps to find frame timing and the tuning error (the two peaks
move in opposite directions with frequency), remove the offset, estimate the
channel at each pilot, smooth it across carriers, interpolate between
pilots, equalize (MMSE) and hand the decoder network, for every data
symbol, the 44 equalized voice values and log10 of the SNR of each of those
carriers.
