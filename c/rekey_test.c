/* Key, unkey, key again: how long until the receiver is decoding the second
 * transmission. The first one ends with the end marker or is cut off, and
 * the pause between them is noise or dead silence.
 * usage: rekey_test WEIGHTS speech16k.raw(f32) SNR OFFSET_HZ END(1 marker, 0 cut off) SILENT(0/1) TRIALS */
#include "chansim.h"
#include "mondrian.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
static int cmp(const void *a, const void *b) { float d = *(const float *)a - *(const float *)b; return (d > 0) - (d < 0); }
int main(int argc, char **argv) {
    if (argc < 8) return 1;
    mondrian_t *m = mondrian_open(argv[1]);
    static float sp[16000 * 4], md[4096], out[MONDRIAN_RX_MAX_OUT(4096)], t_ok[1000];
    FILE *f = fopen(argv[2], "rb");
    if (!m || !f) return 1;
    long ns = (long)fread(sp, 4, 16000 * 4, f);
    float snr = (float)atof(argv[3]), off = (float)atof(argv[4]), want = (snr > 15 ? 15 : snr) - 6;
    int marker = atoi(argv[5]), silent = atoi(argv[6]), trials = atoi(argv[7]), never = 0, nl = 0;
    if (trials > 1000) trials = 1000;
    mondrian_status_t st;
    for (int t = 0; t < trials; t++) {
        chansim_t *c = chansim_open(500 + (unsigned)t);
        chansim_set(c, snr, 0, 0, off, 0.354f);
        mondrian_rx_reset(m);
        long first = 16000 + (long)((t * 7919L) % 89) * 160;      /* first over: 1 to 1.9 s of speech */
        long gap = 400 + (long)((t * 104729L) % 53) * 160;        /* pause: 0.05 to 1.1 s, at 8 kHz */
        long now = 0, start2 = 0, t_good = -1, run_from = -1;
        for (int over = 0; over < 2; over++) {
            mondrian_tx_reset(m);
            long len = over ? ns : first;
            if (over) start2 = now;
            for (long p = 0; p + 160 <= len; p += 160) {
                int n = mondrian_tx(m, sp + p, 160, md);
                chansim_run(c, md, n); mondrian_rx(m, md, n, out); mondrian_rx_status(m, &st);
                now += n;
                /* decoding = locked with a believable SNR and frequency, and it stays that way for 0.6 s */
                int good = st.sync && st.snr_db > want && fabsf(st.freq_offset - off) < 8.0f;
                if (over && !good) { run_from = -1; }
                if (over && good && run_from < 0) run_from = now;
                if (over && t_good < 0 && run_from >= 0 && now - run_from >= 4800 && now - start2 >= 4800) t_good = run_from > start2 ? run_from : start2;
            }
            if (over) break;
            if (marker) { int n = mondrian_tx_end(m, md); chansim_run(c, md, n); mondrian_rx(m, md, n, out); now += n; }
            for (long i = 0; i < gap; i += 80) {
                for (int k = 0; k < 80; k++) md[k] = 0;
                if (!silent) chansim_run(c, md, 80);
                mondrian_rx(m, md, 80, out); now += 80;
            }
        }
        if (t_good < 0) never++; else t_ok[nl++] = (t_good - start2) / 8000.0f;
        chansim_close(c);
    }
    qsort(t_ok, (size_t)nl, sizeof(float), cmp);
    printf("SNR %3.0f dB, first over %s, pause %s: decoding again after %.2f s median, %.2f s worst 10%%, %.2f s worst | never within 4 s: %d (of %d)\n",
           snr, marker ? "ended with marker" : "cut off          ", silent ? "silent" : "noise ",
           nl ? t_ok[nl / 2] : 0, nl ? t_ok[(int)(nl * 0.9)] : 0, nl ? t_ok[nl - 1] : 0, never, trials);
    return 0;
}
