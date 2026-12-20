/* How fast and how reliably the receiver locks onto a transmission that
 * starts in the middle of noise. Each trial: noise for a random time, then
 * the signal, through the channel simulator with its own fading and noise.
 * usage: lock_test WEIGHTS speech16k.raw(f32) SNR DOPPLER DELAY_MS OFFSET_HZ TRIALS */
#include "chansim.h"
#include "mondrian.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
static int cmp(const void *a, const void *b) { float d = *(const float *)a - *(const float *)b; return (d > 0) - (d < 0); }
int main(int argc, char **argv) {
    if (argc < 8) return 1;
    mondrian_t *m = mondrian_open(argv[1]);
    static float sp[16000 * 5], zero[160], md[4096], out[MONDRIAN_RX_MAX_OUT(4096)], t_lock[1000];
    FILE *f = fopen(argv[2], "rb");
    if (!m || !f) return 1;
    long ns = (long)fread(sp, 4, 16000 * 5, f);
    float snr = (float)atof(argv[3]), dop = (float)atof(argv[4]), dly = (float)atof(argv[5]), off = (float)atof(argv[6]);
    int burst = 0, kk;
    int trials = atoi(argv[7]), early = 0, never = 0, good = 0, good_later = 0, nl = 0, after = 0;
    if (trials > 1000) trials = 1000;
    mondrian_tx_set_id(m, "W1AW", "FN31");
    for (int t = 0; t < trials; t++) {
        chansim_t *c = chansim_open(100 + (unsigned)t);
        chansim_set(c, snr, dop, dly, off, 0.354f);
        mondrian_tx_reset(m); mondrian_rx_reset(m);
        long lead = 2400 + (long)((t * 7919L) % 97) * 100, now = 0, t_sync = -1;   /* 0.3 to 1.5 s of noise first, at 8 kHz */
        int ok = 0, ok_later = 0, was_early = 0, ended = 0, relock = 0;
        mondrian_status_t st;
        for (long i = 0; i < lead; i += 80) {
            for (int k = 0; k < 80; k++) md[k] = 0;
            chansim_run(c, md, 80); kk = mondrian_rx(m, md, 80, out); if (kk - 160 > burst) burst = kk - 160; mondrian_rx_status(m, &st);
            now += 80; if (st.sync) was_early = 1;
        }
        long start = now;
        for (long p = 0; p + 160 <= ns; p += 160) {
            int n = mondrian_tx(m, sp + p, 160, md);
            chansim_run(c, md, n); kk = mondrian_rx(m, md, n, out); if (kk - 2 * n > burst) burst = kk - 2 * n; mondrian_rx_status(m, &st);
            now += n;
            if (st.sync && t_sync < 0) { t_sync = now; ok = fabsf(st.freq_offset - off) < 8.0f; }
            if (t_sync >= 0 && now - t_sync >= 24000 && now - t_sync < 24160) ok_later = st.sync && fabsf(st.freq_offset - off) < 8.0f;
        }
        int n = mondrian_tx_end(m, md);
        chansim_run(c, md, n); kk = mondrian_rx(m, md, n, out); if (kk - 2 * n > burst) burst = kk - 2 * n;
        for (int i = 0; i < 300; i++) {                          /* 3 s of noise after the end */
            for (int k = 0; k < 80; k++) md[k] = 0;
            chansim_run(c, md, 80); kk = mondrian_rx(m, md, 80, out); if (kk - 160 > burst) burst = kk - 160; mondrian_rx_status(m, &st);
            if (!st.sync) ended = 1;
            if (ended && st.sync) relock = 1;
        }
        (void)zero;
        early += was_early; after += relock;
        if (t_sync < 0) never++; else { t_lock[nl++] = (t_sync - start) / 8000.0f; good += ok; good_later += ok_later; }
        chansim_close(c);
    }
    qsort(t_lock, (size_t)nl, sizeof(float), cmp);
    printf("SNR %3.0f dB, fading %.0f Hz %.0f ms, offset %+4.0f Hz: lock after %.2f s median, %.2f s worst 10%% | right frequency at lock %3d%%, "
           "3 s later %3d%% | no lock %d | locked on noise before %d, after the end %d (of %d) | largest burst 2n + %d\n", snr, dop, dly, off,
           nl ? t_lock[nl / 2] : 0, nl ? t_lock[(int)(nl * 0.9)] : 0, nl ? 100 * good / nl : 0, nl ? 100 * good_later / nl : 0, never, early, after, trials, burst);
    return 0;
}
