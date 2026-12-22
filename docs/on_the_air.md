# On the air

Mondrian needs nothing from a radio beyond what an SSB voice contact needs: an audio input,
an audio output, and a way to key the transmitter. This page covers connecting a radio,
setting it up and setting the levels, and what to expect on the band. It assumes the desktop
app ([desktop.md](desktop.md)); a program of your own has to meet the same requirements
([library.md](library.md)).

> Mondrian has been tested on a simulated channel only. No measurements on the air have been
> published yet, so your reports are welcome.

## What you need

- **An SSB transceiver** for the band you want, with upper sideband.
- **A sound card connection to it:**
  - the radio's own USB audio (most radios from the last fifteen years);
  - or an external interface (SignaLink, a homebrew isolation-transformer box, and the
    like);
  - or the sound card of the computer itself, wired to the radio's data or accessory jack.
- **A way to key it:** a serial port (the radio's USB CAT port, or a USB-serial adapter driving
  a transistor) whose RTS or DTR line keys the radio; or VOX; or the radio's own PTT
  button.
- **A microphone and headphones or a speaker** on the computer. With the radio's sound card
  carrying the signal, these are separate devices.

The computer needs no more than a few percent of one modern core.

## Connecting it in the app

In **Radio** mode, choose four sound devices under Settings > Audio devices:

| Device | Is |
|---|---|
| Microphone | what you speak into |
| Speaker | where received speech plays |
| Radio input | the radio's receive audio (the USB "microphone" a radio offers, or the interface's input) |
| Radio output | the radio's transmit audio (the USB "speaker" a radio offers, or the interface's output) |

Any sample rate the devices offer works: the app converts to 16 and 8 kHz.

Under Settings > Push to talk, choose how the transmitter is keyed (**Keying**):
- **Serial port RTS, DTR, or both:** pick the **Port**. Both lines are released
  when the port opens, so opening it does not key the radio.
  - With a CAT port, set the radio to key on that line. Many radios have a menu item such
    as "USB keying (data): RTS".
- **None (VOX, or key the radio yourself):** keying by hand works, as long as you key before
  pressing PTT in the app and release after the app has finished (when the PTT button no
  longer says **TRANSMITTING**).

## Setting up the radio

### Mode and filters

- **Upper sideband (USB), on every band.** Lower sideband turns the signal upside down, and
  the receiver will not find it.
- **Use the radio's data mode** (USB-D, DATA-U, PKT) if it has one. That usually switches off
  the speech processing below and takes audio from the rear connector or USB.
- **Filter at least 2.4 kHz wide, passing 350 to 2650 Hz.**
  - Narrower filters cut off the outer carriers. The decoder treats them as faded and the
    voice gets rougher.
  - Some radios narrow the data mode's filter by default (to 500 Hz or so, for narrow data
    modes). Widen it.
  - Pass-band tuning or IF shift should be centred.

### Transmit

- **Turn off the speech processor (compressor), the transmit equalizer and any noise gate.**
  They change the signal's amplitude and phase and add distortion. The digital modes need it
  clean.
- **Turn off VOX** if you are keying by serial port.
- **Monitor off** (or low), so it does not feed back into the radio input.

### Receive

- **Turn off noise reduction, the noise blanker and the automatic notch.** All three damage
  the signal in ways the receiver cannot undo. The notch in particular takes out carriers.
- **AGC:** fast or medium is fine. The receiver is not bothered by the level changing.
- **Leave RIT off,** or at zero, at both ends. The receiver corrects the tuning by itself.

## Levels

### Transmit level

The signal is not like speech: while transmitting it is always there, at full level, even
when you pause.

1. Transmit into a dummy load first.
2. Raise **TX level** in the app (or the radio's data-input gain) from low, until the output
   power stops rising, then come back down until the **ALC does not move**. ALC action
   distorts the signal just like a clipping amplifier.
3. The peaks of the signal are about 3 dB above its average. An average of around half the
   radio's rated power, measured on an average-reading meter, is the most to aim for.
   - A peak-reading wattmeter shows about twice that.
   - Many radios are rated for 100% duty only at reduced power. Follow the manual's figure
     for digital modes, and for long transmissions.
4. The app's **Radio out** meter shows the level sent to the sound card. It should never
   reach CLIP. Use the radio's input gain or the system mixer to set the rest.

Too much level does not make the signal louder; it splatters onto neighbouring frequencies
and makes it harder to decode.

### Receive level

- Set the radio's receive audio output (the USB "audio out level", or the interface's knob)
  so that the **Radio in** meter in the app moves well up on band noise and **never shows
  CLIP**, even on the strongest signals.
- Any level in between works. The receiver measures the signal against the noise, not
  against a fixed level.
- Keep the system's microphone boost and "enhancements" (Windows) off for the radio input.

### Microphone

An ordinary voice recording level: peaks well below full scale. `examples/speech.wav` peaks at
-9 dBFS. Turn off the computer's own noise suppression and automatic gain for the microphone,
if they change the character of the voice. A headset avoids picking up the received speech.

## Making a contact

1. Agree on a frequency (a dial frequency, upper sideband) with the other station. Both of you
   tune to the same dial frequency.
   - Being up to about 200 Hz apart is fine: the receiver finds the signal and shows the
     error (*tuning* in the Operate window).
   - If it shows a large error, the other station is off; touch nothing. If you both drift
     with temperature, the receiver follows.
2. Check that the frequency is clear: listen, and look at the waterfall.
3. Hold PTT (button or space bar) and talk. Release PTT when you have finished.
   - Do not release in the middle of the last word. The app first finishes sending what you
     said, then un-keys the radio a moment later.
   - The other station's receiver mutes the instant it receives the end marker.
4. When the other station transmits, the app locks (usually within a fifth of a second),
   shows the SNR, and starts playing speech about 0.4 s after their signal appears.
5. Their callsign and grid show in the Operate window and under **Stations heard** after
   about 5 s of their transmission.

The first tenth of a second or so of each transmission is not heard: the receiver needs it to
lock. Start talking right after pressing PTT, but there is no need to wait.

### What signal reports mean

The SNR the app shows is measured in a 3 kHz bandwidth, the way SSB reports are usually
meant. As a rough guide from the simulations ([results.md](results.md)):

| SNR | What to expect |
|---|---|
| above 10 dB | full quality |
| 0 to 10 dB | clear, a little rough |
| -4 to 0 dB | rougher but understandable; in noise alone, better than SSB at the same peak power |
| below -5 dB | hard going; the station ID still decodes, given time |

Fading takes quality away at every level: compare the tables for noise only and for fading in
[results.md](results.md).

### When it does not lock

| Symptom | Check |
|---|---|
| a signal on the waterfall, but no lock | the sideband (both ends upper), the filter width, noise reduction or the notch on, more than about 200 Hz off tune |
| locks, then loses it | the signal fading below -7 dB for more than 1.5 s; or the input clipping |
| locks on its own signal | the radio input hearing the radio output: monitor on, or a cable picking it up |
| wrong frequency shown, rough speech | multipath fooled the first estimate; it corrects itself within about a second |
| no callsign | the sender has not set one, or the signal has not been there 5 s yet |
| the other station hears the end of a word missing | radio un-keyed too early: keyed by hand and released before the app stopped showing **TRANSMITTING** |

**Recording helps.** To look into a problem, record the radio's receive audio with any audio
recorder (Audacity, for example) and replay it through the command-line tool (`mondrian rx`,
after converting it to 8 kHz; see [cli.md](cli.md)). With `MONDRIAN_DEBUG` set, it reports
every attempt to lock. The app's own **Record received speech** button saves the decoded
speech, not the signal.

## Regulations

Whether, where and how you may transmit Mondrian is decided by your licence, not by this
software.
- **Licence and band plan.** Many countries allow amateur digital voice in the phone parts of
  the HF bands, at a bandwidth comparable to SSB. Check your own licence conditions and band
  plan, including any limits on bandwidth and on how the signal must be described.
- **Identification.** The station ID on the slow data channel is a convenience. It may not
  count as identification under your rules. Identify as your licence requires, for example
  by voice or CW, if in doubt.
- **No encryption.** Mondrian does not encrypt. Its signal is specified openly in
  [waveform.md](waveform.md), so anyone with this software can listen.
- **Unattended operation.** The **Time-out** (Settings > Push to talk, 180 s by default) ends a
  transmission that has been left on.
