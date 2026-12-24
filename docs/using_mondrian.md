# Using Mondrian in your own program

Everything is in `c/mondrian.h`. Speech is 16 kHz mono float within +/-1. The radio side
is 8 kHz mono float: ordinary audio, into and out of an SSB radio.

This is the short version. The whole API, with examples in C, C++ and Python, is in
[library.md](library.md), and connecting a radio is in [on_the_air.md](on_the_air.md).

## Adding it

- Add `c/mondrian.c`, `c/mondrian.h` and `c/rx.inc`. Only `mondrian.c` is compiled; it
  includes `rx.inc`.
- Compile with `-O3 -ffast-math`, in debug builds too: without optimisation it is
  several times slower.
- Ship one weights file with your program and give its path to `mondrian_open`, which
  returns NULL if it cannot read it:
  - `weights/mondrian.bin`: Mondrian, 15 MB, 8-bit, about 67 MB of memory.
  - `weights/mondrian_lite.bin`: Mondrian Lite, 3.2 MB, 8-bit, about 21 MB of memory and
    about a quarter of the computing. For small processors.
- **Any station understands any other** as long as the signal number is the same: Mondrian
  and Mondrian Lite send the same signal, and the 8-bit and 32-bit files work together.
  Nothing has to be set. Your program can offer both files, or open both and use one to
  send and the other to receive.
- The Lite file needs the library from 23 December 2026 or later; older copies refuse it
  (`mondrian_open` returns NULL).

## Rules

- Use one `mondrian_t` from one thread at a time.
- Run one receiver at a time per process: some working memory is shared between
  receivers, also of different `mondrian_t`.
- Do not call it on a real-time audio thread. The receiver works in lumps of 120 ms of
  signal, about 7 ms of computing each on an Apple M5 Max. When it locks it can hand over up to ten
  frames at once. Keep some speech queued ahead of the speaker.
- Call `mondrian_tx_reset` before a transmission, and `mondrian_rx_reset` after transmitting
  or changing frequency.

## Transmitting

1. `mondrian_tx_set_id(m, "W1AW", "FN31")`. The grid may be `""`. It returns -1 for a callsign it
   cannot send: up to two characters, a digit, up to three letters.
2. Give `mondrian_tx` speech as it comes, in pieces of any size. `out` needs room for
   `n / 2 + 1024` samples.
3. At the end call `mondrian_tx_end` and send that too, or the last word is lost. `out` needs
   room for 2048 samples.

Into the radio:

- Upper sideband, with a filter at least 2.4 kHz wide (350 to 2650 Hz).
- **Turn off the speech processor, equalizer and noise reduction.** Use the data mode if the
  radio has one.
- Set the level so that the ALC does not move. The signal's peaks are about 3 dB above its
  average.
- The stream may not have gaps.

## Receiving

1. Give `mondrian_rx` the radio's audio at 8 kHz, in pieces of any size and at any level that
   does not clip. `out` needs room for `MONDRIAN_RX_MAX_OUT(n)` samples.
2. It returns 0 while there is no signal. It finds one by itself up to about 200 Hz off tune.
3. Play what comes out as it is. Turn off noise reduction, noise blanker and notch in the radio.

`mondrian_rx_status` gives lock, SNR in 3 kHz, tuning error, callsign and grid. The other calls in
`mondrian.h` are for displays.

## Example

`c/mondrian_cli.c` is a complete small program: files in, files out.

## On the air

In many countries amateur transmissions may not hide their meaning. The signal is specified
in [waveform.md](waveform.md), and the code and weights are public. Check the rules where
you are before you transmit.
