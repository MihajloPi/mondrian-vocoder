/* Mondrian: neural digital voice for HF radio.
 * Plain C99, no dependencies beyond libm. MIT license.
 *
 * Speech is 16 kHz mono float in +-1. Modem audio is 8 kHz mono float: feed
 * it to (or take it from) an SSB radio with a 2.4 kHz or wider filter.
 */
#ifndef MONDRIAN_C_MONDRIAN_H_
#define MONDRIAN_C_MONDRIAN_H_

#ifdef __cplusplus
extern "C" {
#endif

enum { kMondrianSpeechRate = 16000 };
enum { kMondrianModemRate = 8000 };
enum {
  kMondrianSpeechFrame = 480
}; /* speech samples per data symbol (30 ms) */

typedef struct Mondrian Mondrian;

/* Load a weights file. NULL on failure. */
Mondrian* MondrianOpen(const char* weights_path);
void MondrianClose(Mondrian* m);

/* ---- transmit ---- */
/* Station ID sent on the slow data channel; NULL or "" sends idle bits.
 * Returns 0, or -1 if the callsign cannot be packed. */
int MondrianTxSetId(Mondrian* m, const char* callsign, const char* grid);
/* Start a new transmission (resets encoder and framing). */
void MondrianTxReset(Mondrian* m);
/* Feed speech, get modem audio. Any n; out needs room for n/2 + 1024
 * samples. Returns the number of modem samples written. */
int MondrianTx(Mondrian* m, const float* speech, int n, float* out);
/* End the transmission: flushes the last frame and the closing pilot.
 * Also sends the end marker that mutes receivers at once.
 * out needs room for 2048 samples. */
int MondrianTxEnd(Mondrian* m, float* out);

/* ---- receive ---- */
typedef struct {
  int sync;          /* 1 while locked to a signal */
  float snr_db;      /* estimated SNR in 3 kHz */
  float freq_offset; /* Hz */
  char callsign[12]; /* last decoded station ID, "" if none */
  char grid[8];
} MondrianStatus;

void MondrianRxReset(Mondrian* m);
/* Feed modem audio, get speech. Any n. Returns the number of speech samples
 * written (0 while unlocked). Speech normally comes 1920 samples at a time,
 * but at the moment of lock the receiver decodes everything it had buffered
 * while searching, up to ten frames in one call: out needs room for
 * MONDRIAN_RX_MAX_OUT(n) samples. */
#define MONDRIAN_RX_MAX_OUT(n) (2 * (n) + 19200)
int MondrianRx(Mondrian* m, const float* modem, int n, float* out);
void MondrianRxStatus(const Mondrian* m, MondrianStatus* st);

/* For a constellation display: the equalized symbols of the last frame
 * (kMondrianScopePoints I/Q pairs, 4 symbols x 47 carriers) and the SNR of
 * each of the 47 carriers in dB. Either pointer may be NULL. Returns the
 * number of points, 0 while unlocked. Costs nothing extra. */
enum { kMondrianScopePoints = 188 };
enum { kMondrianCarriers = 47 };
int MondrianRxScope(const Mondrian* m, float* iq, float* carrier_snr_db);

/* The pilots with their chirp taken off, two views for a display.
 * MondrianRxImpulse: while locked, the channel's impulse response as the
 * latest pilot saw it: power at kMondrianImpulsePoints delays, 0.125 ms
 * apart, from -1.5 ms to +6.375 ms around the receiver's timing. A single
 * path is one spike; multipath shows as more. Returns the number of points,
 * 0 while unlocked.
 * MondrianRxSearch: what the last search for a signal saw: the pilot
 * correlation across one 240 ms frame pair, in kMondrianSearchPoints bins of
 * 1 ms, as a ratio to its mean (a lock needs a spike of about
 * kMondrianSearchThreshold). Searches run only while unlocked. Returns the
 * number of searches made so far, so a caller can tell when it is new. */
enum { kMondrianImpulsePoints = 64 };
enum { kMondrianSearchPoints = 240 };
static const float kMondrianSearchThreshold = 9.0f;
int MondrianRxImpulse(const Mondrian* m, float* power);
long MondrianRxSearch(const Mondrian* m, float* ratio);

/* For a data display: the newest soft bits of the 25 bit/s slow data channel
 * as received, before any decoding, oldest first (positive = 0, negative =
 * 1, size = confidence). Copies up to n of them (at most
 * kMondrianDataHist) and returns the number of bits received since the
 * receiver was reset, so a caller can tell how many are new. */
enum { kMondrianDataHist = 48 };
long MondrianRxData(const Mondrian* m, float* soft, int n);

/* ---- for tests: the network halves on their own ---- */
/* One 480-sample speech frame -> 44 complex voice symbols (88 floats). */
void MondrianEncodeFrame(Mondrian* m, const float* speech480, float* sym88);
/* 44 equalized symbols (88 floats) + 44 log10-SNR values -> speech.
 * Returns samples written to out (0 or 480). */
int MondrianDecodeFrame(Mondrian* m, const float* sym88, const float* csi44,
                        float* out);
/* For tests: on = 0 turns off the random phases of the noise part, which makes
 * the decoder repeatable. A receiver reset turns them back on. */
void MondrianDecoderNoise(Mondrian* m, int on);

#ifdef __cplusplus
}
#endif
#endif  // MONDRIAN_C_MONDRIAN_H_
