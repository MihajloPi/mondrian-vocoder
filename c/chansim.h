/* Simple HF channel simulator for demos and tests (not part of the codec). */
#ifndef MONDRIAN_CHANSIM_H
#define MONDRIAN_CHANSIM_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct chansim chansim_t;
chansim_t *chansim_open(unsigned seed);
void chansim_close(chansim_t *c);
/* snr_db: SNR in 3 kHz for a signal of rms `ref_rms`. doppler_hz = 0: no
 * fading. delay_ms: second path delay. offset_hz: tuning error. */
void chansim_set(chansim_t *c, float snr_db, float doppler_hz, float delay_ms, float offset_hz, float ref_rms);
/* A radio's receive filter after the channel: passes lo_hz to hi_hz (about
 * 200 Hz wide skirts, 9 ms delay). hi_hz = 0 turns it off, which is the default. */
void chansim_filter(chansim_t *c, float lo_hz, float hi_hz);
/* Process 8 kHz audio in place. */
void chansim_run(chansim_t *c, float *x, int n);

#ifdef __cplusplus
}
#endif
#endif
