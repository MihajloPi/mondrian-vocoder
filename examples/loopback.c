/* Mondrian library example: speech -> transmitter -> receiver -> speech, in
 * 20 ms blocks, the way a live program calls it. No radio in between, so the
 * output should be clean speech, about 0.3 s late.
 *
 *   loopback WEIGHTS in.f32 out.f32
 *
 * in.f32 and out.f32 are raw 32-bit float, mono, 16 kHz. Build:
 *   cc -O3 -ffast-math -Ic examples/loopback.c c/mondrian.c -lm -o loopback
 * or with CMake: the target mondrian_example_loopback. */
#include "mondrian.h"

#include <stdio.h>
#include <string.h>

#define BLOCK 320                            /* 20 ms of speech at 16 kHz */

int main(int argc, char **argv) {
    if (argc != 4) {
        fprintf(stderr, "usage: loopback WEIGHTS in.f32 out.f32\n");
        return 1;
    }

    /* 1. Load the model. NULL if the file is missing or is not a Mondrian model. */
    mondrian_t *m = mondrian_open(argv[1]);
    if (!m) { fprintf(stderr, "cannot load weights %s\n", argv[1]); return 1; }

    FILE *in = fopen(argv[2], "rb"), *out = fopen(argv[3], "wb");
    if (!in || !out) { fprintf(stderr, "cannot open the files\n"); mondrian_close(m); return 1; }

    /* Buffers, sized by the rules in mondrian.h:
     *   mondrian_tx:     n / 2 + 1024 samples out (and 2048 for mondrian_tx_end)
     *   mondrian_rx:     MONDRIAN_RX_MAX_OUT(n) samples out */
    static float speech[BLOCK];
    static float modem[2048];
    static float heard[MONDRIAN_RX_MAX_OUT(2048)];
    long total_in = 0, total_out = 0;
    int was_locked = 0, ever_locked = 0;

    /* 2. Station ID, then start a transmission. */
    if (mondrian_tx_set_id(m, "W1AW", "FN31") != 0) fprintf(stderr, "callsign cannot be sent\n");
    mondrian_tx_reset(m);

    /* 3. The stream: speech in, modem audio out, modem audio in, speech out. */
    size_t got;
    while ((got = fread(speech, sizeof(float), BLOCK, in)) > 0) {
        int n = mondrian_tx(m, speech, (int)got, modem);       /* 8 kHz audio for the radio  */
        int k = mondrian_rx(m, modem, n, heard);               /* 16 kHz speech; 0 while unlocked */
        fwrite(heard, sizeof(float), (size_t)k, out);
        total_in += (long)got; total_out += k;

        mondrian_status_t st;
        mondrian_rx_status(m, &st);
        if (st.sync != was_locked) {
            /* At the moment of lock the SNR estimate is not ready yet: it
             * needs the first decoded frame, so it is printed further down. */
            printf("%6.2f s  %s\n", total_in / 16000.0, st.sync ? "locked" : "signal gone");
            was_locked = st.sync;
            ever_locked |= st.sync;
        } else if (st.sync && total_in % 16000 == 0) {
            printf("%6.2f s  SNR %.1f dB, tuning %+.1f Hz\n", total_in / 16000.0, st.snr_db, st.freq_offset);
        }
    }

    /* 4. End the transmission: the last frame, a closing pilot and the end
     *    marker. Without this the last word is lost. Then a little silence, as
     *    a radio would hear after the transmitter drops. */
    int n = mondrian_tx_end(m, modem);
    int k = mondrian_rx(m, modem, n, heard);
    fwrite(heard, sizeof(float), (size_t)k, out); total_out += k;
    memset(modem, 0, sizeof modem);
    for (int i = 0; i < 4; i++) {                              /* 4 x 2048 samples: about 1 s */
        k = mondrian_rx(m, modem, 2048, heard);
        fwrite(heard, sizeof(float), (size_t)k, out); total_out += k;
    }

    mondrian_status_t st;
    mondrian_rx_status(m, &st);
    printf("in %.2f s, out %.2f s, still locked: %s, station: %s %s\n", total_in / 16000.0, total_out / 16000.0,
           st.sync ? "yes" : "no", st.callsign[0] ? st.callsign : "(none)", st.grid);

    fclose(in);
    fclose(out);
    mondrian_close(m);
    return ever_locked ? 0 : 1;                                 /* the station ID needs 4.8 s of signal */
}
