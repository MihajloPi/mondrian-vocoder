# Listening samples

Received speech from the C library over a simulated HF channel (`src/chansim.c`): 0 dB SNR
in 3 kHz with a steady signal, and 5 dB with two fading paths (1 Hz, 2 ms). `mondrian` is
Mondrian at both ends, `lite` is Mondrian Lite at both ends.

| Voice | From |
|---|---|
| `low_voiced_man` | LibriSpeech train-clean-360, speaker 7832, 7832-114468-0000 |
| `japanese_woman` | FLEURS, ja_jp, 18091133708988275999 |

Neither speaker, nor Japanese, was used to train the model. Both recordings are
[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/); each was converted to 16 kHz,
trimmed and brought to the same loudness, then sent through Mondrian.
