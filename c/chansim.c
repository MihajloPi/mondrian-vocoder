/* Simple HF channel simulator: two fading paths (Watterson style), tuning
 * error, white noise. MIT license. */
#include "chansim.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
static const double kFs = 8000.0;
enum { kHt = 63 };   /* Hilbert transformer taps */
enum { kMaxd = 64 }; /* max path delay, samples */
enum { kFt = 145 };  /* receive filter taps */

struct ChanSim {
  unsigned long long rng;
  float snr_db, doppler, offset, ref;
  int delay;
  float hist[kHt], hil[kHt];
  float dre[kMaxd], dim[kMaxd];
  int dpos;
  double g[2][2], gs[2][2][2]; /* path gains (re, im) and filter states */
  double ph;
  int warm;
  float flo, fhi, fir[kFt], fhist[kFt];
  int fpos;
};

static double Uni(ChanSim* c) {
  c->rng ^= c->rng << 13;
  c->rng ^= c->rng >> 7;
  c->rng ^= c->rng << 17;
  return (double)(c->rng >> 11) / 9007199254740992.0;
}

static double Gauss(ChanSim* c) {
  double u = Uni(c) + 1e-12, v = Uni(c);
  return sqrt(-2 * log(u)) * cos(2 * M_PI * v);
}

ChanSim* ChanSimOpen(unsigned seed) {
  ChanSim* c = calloc(1, sizeof *c);
  c->rng =
      0x9E3779B97F4A7C15ULL ^ ((unsigned long long)seed * 2654435761ULL + 1);
  for (int i = 0; i < kHt; i++) {
    int n = i - kHt / 2;
    double w = 0.54 - 0.46 * cos(2 * M_PI * i / (kHt - 1));
    c->hil[i] = (n & 1) ? (float)(2.0 / (M_PI * n) * w) : 0.0f;
  }
  ChanSimSet(c, 40, 0, 0, 0, 0.25f);
  c->g[0][0] = 1;
  c->g[1][0] = 0;
  return c;
}

void ChanSimClose(ChanSim* c) { free(c); }

void ChanSimSet(ChanSim* c, float snr_db, float doppler_hz, float delay_ms,
                float offset_hz, float ref_rms) {
  c->snr_db = snr_db;
  c->doppler = doppler_hz;
  c->offset = offset_hz;
  c->ref = ref_rms;
  c->delay = (int)(delay_ms * 8.0f + 0.5f);
  if (c->delay >= kMaxd) c->delay = kMaxd - 1;
}

void ChanSimFilter(ChanSim* c, float lo_hz, float hi_hz) {
  if (lo_hz == c->flo && hi_hz == c->fhi) return;
  c->flo = lo_hz;
  c->fhi = hi_hz;
  for (int i = 0; i < kFt; i++) { /* windowed sinc band-pass */
    int n = i - kFt / 2;
    double a = 2 * lo_hz / kFs, b = 2 * hi_hz / kFs;
    double h = n ? (sin(M_PI * b * n) - sin(M_PI * a * n)) / (M_PI * n) : b - a;
    double w = 0.42 - 0.5 * cos(2 * M_PI * i / (kFt - 1)) +
               0.08 * cos(4 * M_PI * i / (kFt - 1));
    c->fir[i] = (float)(h * w);
  }
}

static void GainsStep(ChanSim* c, double a, double drive) {
  for (int p = 0; p < 2; p++)
    for (int q = 0; q < 2; q++) {
      c->gs[p][q][0] = a * c->gs[p][q][0] + (1 - a) * drive * Gauss(c);
      c->gs[p][q][1] = a * c->gs[p][q][1] + (1 - a) * c->gs[p][q][0];
      c->g[p][q] = 0.5 * c->gs[p][q][1]; /* each path: mean power 1/2 */
    }
}

void ChanSimRun(ChanSim* c, float* x, int n) {
  double noise = c->ref * pow(10.0, -c->snr_db / 20.0) * sqrt(4000.0 / 3000.0);
  /* Path gains: complex noise through two one-pole low-pass stages whose
   * bandwidth follows the Doppler spread (close to the Gaussian shape).
   * drive makes the output of the cascade unit variance. */
  double a = c->doppler > 0 ? exp(-2 * M_PI * (c->doppler * 0.6) / kFs) : 0.0;
  double drive = sqrt((1 + a) * (1 + a) * (1 + a) / ((1 - a) * (1 + a * a)));
  if (c->doppler > 0 && !c->warm) { /* skip the start-up transient */
    for (int i = 0; i < 60000; i++) GainsStep(c, a, drive);
    c->warm = 1;
  }
  for (int i = 0; i < n; i++) {
    memmove(c->hist, c->hist + 1, sizeof(float) * (kHt - 1));
    c->hist[kHt - 1] = x[i];
    float re = c->hist[kHt / 2], im = 0;
    for (int k = 0; k < kHt; k++) im += c->hil[k] * c->hist[kHt - 1 - k];
    c->dre[c->dpos] = re;
    c->dim[c->dpos] = im;
    int d = (c->dpos - c->delay + kMaxd) % kMaxd;
    c->dpos = (c->dpos + 1) % kMaxd;
    double yr = re, yi = im;
    if (c->doppler > 0) {
      GainsStep(c, a, drive);
      yr = c->g[0][0] * re - c->g[0][1] * im + c->g[1][0] * c->dre[d] -
           c->g[1][1] * c->dim[d];
      yi = c->g[0][0] * im + c->g[0][1] * re + c->g[1][0] * c->dim[d] +
           c->g[1][1] * c->dre[d];
    }
    c->ph += 2 * M_PI * c->offset / kFs;
    if (c->ph > M_PI) c->ph -= 2 * M_PI;
    x[i] = (float)(yr * cos(c->ph) - yi * sin(c->ph) + noise * Gauss(c));
    if (c->fhi > 0) {
      c->fhist[c->fpos] = x[i];
      float y = 0;
      for (int k = 0; k < kFt; k++)
        y += c->fir[k] * c->fhist[(c->fpos - k + kFt) % kFt];
      c->fpos = (c->fpos + 1) % kFt;
      x[i] = y;
    }
  }
}
