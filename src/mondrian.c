/* Mondrian: neural digital voice for HF radio. See mondrian.h. MIT license. */
#include "mondrian.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* MSVC's C compiler spells the C99 keyword its own way unless in C11 mode. */
#if defined(_MSC_VER) && !defined(__clang__) && \
    (!defined(__STDC_VERSION__) || __STDC_VERSION__ < 201112L)
#define restrict __restrict
#endif

/* ------------------------------------------------------------ numerology */
enum { kFs = 8000 };
enum { kNfft = 160 };
enum { kNcp = 32 };
enum { kNsym = (kNfft + kNcp) };
enum { kK0 = 7 };
enum { kNc = 47 };
enum { kNd = 4 };
enum { kNf = (kNd + 1) };
enum { kNslot = 3 };
enum { kNv = (kNc - kNslot) };
enum { kOs = 4 };
enum { kNbig = (kOs * kNfft) };
static const double kClipDb = 1.0;
enum { kClipIters = 4 };
enum { kNwin = 4 };
enum { kTxTaps = 71 };
static const float kTxGain =
    0.5f; /* modem audio = real(envelope) * kTxGain, peaks near 0.8 */
enum { kFrame = (kNf * kNsym) };

enum { kHop = 160 };
enum { kAwin = 640 };
enum { kNbin = (kAwin / 2 + 1) };
enum {
  kNfeat = (3 * kNbin)
}; /* log magnitude, then phase advance as cos and sin */
enum { kRatio = 3 };
enum { kDwk = 7 };
enum { kNbank = 4 };
enum { kIdBlock = 120 };

typedef struct {
  float re, im;
} Cpx;

/* ------------------------------------------------------------------- FFT */
/* Small mixed-radix complex FFT (any length; used for 160 and 640). */
typedef struct {
  int n;
  Cpx* tw;
  Cpx* tmp;
} FftPlan;

static void FftInit(FftPlan* f, int n) {
  f->n = n;
  f->tw = malloc(sizeof(Cpx) * n);
  f->tmp = malloc(sizeof(Cpx) * n);
  for (int i = 0; i < n; i++) {
    double a = -2.0 * M_PI * i / n;
    f->tw[i].re = (float)cos(a);
    f->tw[i].im = (float)sin(a);
  }
}

static void FftFree(FftPlan* f) {
  free(f->tw);
  free(f->tmp);
}

static void FftRec(const FftPlan* f, const Cpx* in, Cpx* out, int n,
                   int stride) {
  if (n == 1) {
    out[0] = in[0];
    return;
  }
  int p = 2;
  while (n % p) p++;
  int m = n / p, ts = f->n / n;
  for (int q = 0; q < p; q++)
    FftRec(f, in + q * stride, out + q * m, m, stride * p);
  Cpx t[8];
  if (p == 2) {
    for (int k = 0; k < m; k++) {
      Cpx a = out[k], b = out[k + m], w = f->tw[k * ts];
      float br = b.re * w.re - b.im * w.im, bi = b.re * w.im + b.im * w.re;
      out[k].re = a.re + br;
      out[k].im = a.im + bi;
      out[k + m].re = a.re - br;
      out[k + m].im = a.im - bi;
    }
    return;
  }
  for (int k = 0; k < m; k++) {
    for (int q = 0; q < p; q++) t[q] = out[k + q * m];
    for (int r = 0; r < p; r++) {
      int idx = k + r * m;
      float sr = t[0].re, si = t[0].im;
      for (int q = 1; q < p; q++) {
        Cpx w = f->tw[(int)(((long)q * idx * ts) % f->n)];
        sr += t[q].re * w.re - t[q].im * w.im;
        si += t[q].re * w.im + t[q].im * w.re;
      }
      out[idx].re = sr;
      out[idx].im = si;
    }
  }
}

/* Forward transform, unscaled. */
static void FftFwd(const FftPlan* f, const Cpx* in, Cpx* out) {
  FftRec(f, in, out, f->n, 1);
}

/* Inverse transform, unscaled (sum of X[k] e^{+j...}). in is clobbered. */
static void FftInv(const FftPlan* f, Cpx* in, Cpx* out) {
  for (int i = 0; i < f->n; i++) in[i].im = -in[i].im;
  FftRec(f, in, out, f->n, 1);
  for (int i = 0; i < f->n; i++) out[i].im = -out[i].im;
}

/* -------------------------------------------------------------------- NN */
#if defined(__GNUC__) || defined(__clang__)
/* Eight sums of four floats each: one sum alone waits for its own last
 * addition, so the processor's multipliers would be idle most of the time. */
typedef float v4_t __attribute__((vector_size(16), aligned(4), may_alias));
static float Dot(const float* restrict a, const float* restrict b, int n) {
  v4_t s0 = {0}, s1 = s0, s2 = s0, s3 = s0, s4 = s0, s5 = s0, s6 = s0, s7 = s0;
  int i = 0;
  for (; i + 31 < n; i += 32) {
    const v4_t *p = (const v4_t*)(a + i), *q = (const v4_t*)(b + i);
    s0 += p[0] * q[0];
    s1 += p[1] * q[1];
    s2 += p[2] * q[2];
    s3 += p[3] * q[3];
    s4 += p[4] * q[4];
    s5 += p[5] * q[5];
    s6 += p[6] * q[6];
    s7 += p[7] * q[7];
  }
  s0 += s1 + s2 + s3 + s4 + s5 + s6 + s7;
  float t = s0[0] + s0[1] + s0[2] + s0[3];
  for (; i < n; i++) t += a[i] * b[i];
  return t;
}
#else
static float Dot(const float* restrict a, const float* restrict b, int n) {
  float s0 = 0, s1 = 0, s2 = 0, s3 = 0;
  int i = 0;
  for (; i + 3 < n; i += 4) {
    s0 += a[i] * b[i];
    s1 += a[i + 1] * b[i + 1];
    s2 += a[i + 2] * b[i + 2];
    s3 += a[i + 3] * b[i + 3];
  }
  for (; i < n; i++) s0 += a[i] * b[i];
  return (s0 + s1) + (s2 + s3);
}
#endif

/* y = W x + b (or y += W x when b is NULL) */
static void Matvec(const float* weights, const float* b, const float* x,
                   float* y, int out, int in) {
  for (int o = 0; o < out; o++)
    y[o] = (b ? b[o] : y[o]) + Dot(weights + (size_t)o * in, x, in);
}

static void Layernorm(const float* w, const float* b, const float* x, float* y,
                      int n) {
  float mean = 0, var = 0;
  for (int i = 0; i < n; i++) mean += x[i];
  mean /= n;
  for (int i = 0; i < n; i++) var += (x[i] - mean) * (x[i] - mean);
  float inv = 1.0f / sqrtf(var / n + 1e-5f);
  for (int i = 0; i < n; i++) y[i] = (x[i] - mean) * inv * w[i] + b[i];
}

typedef struct {
  int dim, hid;
  const float *dw, *dwb, *nw, *nb, *w1, *b1, *w2, *b2, *gamma;
  float* hist; /* kDwk frames of dim, oldest first */
} Block;

static const float* Take(const float** p, size_t n) {
  const float* r = *p;
  *p += n;
  return r;
}

static void BlockInit(Block* b, const float** p, int dim, int mult) {
  b->dim = dim;
  b->hid = dim * mult;
  b->dw = Take(p, (size_t)dim * kDwk);
  b->dwb = Take(p, dim);
  b->nw = Take(p, dim);
  b->nb = Take(p, dim);
  b->w1 = Take(p, (size_t)b->hid * dim);
  b->b1 = Take(p, b->hid);
  b->w2 = Take(p, (size_t)dim * b->hid);
  b->b2 = Take(p, dim);
  b->gamma = Take(p, dim);
  b->hist = calloc((size_t)kDwk * dim, sizeof(float));
}

/* One frame through a ConvNeXt block, in place. scratch needs 2*dim + hid. */
static void BlockStep(Block* b, float* x, float* scratch) {
  int d = b->dim;
  float *y = scratch, *z = scratch + d, *h = scratch + 2 * d;
  memmove(b->hist, b->hist + d, sizeof(float) * (size_t)(kDwk - 1) * d);
  memcpy(b->hist + (size_t)(kDwk - 1) * d, x, sizeof(float) * d);
  for (int c = 0; c < d; c++) {
    float s = b->dwb[c];
    for (int t = 0; t < kDwk; t++)
      s += b->dw[c * kDwk + t] * b->hist[(size_t)t * d + c];
    y[c] = s;
  }
  Layernorm(b->nw, b->nb, y, z, d);
  Matvec(b->w1, b->b1, z, h, b->hid, d);
  for (int i = 0; i < b->hid; i++)
    h[i] = 0.5f * h[i] * (1.0f + erff(h[i] * 0.70710678f));
  Matvec(b->w2, b->b2, h, y, d, b->hid);
  for (int c = 0; c < d; c++) x[c] += y[c] * b->gamma[c];
}

/* ----------------------------------------------------------------- state */
struct Mondrian {
  float* weights;
  int edim, en1, en2, ddim, ddim2, dn1, dn2,
      mult; /* ddim at 33 frames/s, ddim2 at 100 */
  int big;  /* the largest width */
  FftPlan f160, f640;
  float win[kAwin];
  float* scratch;

  /* encoder */
  const float *e_inp, *e_inpb, *e_down, *e_downb, *e_nw, *e_nb, *e_out, *e_outb;
  Block *eb1, *eb2;
  float abuf[kAwin];      /* last 640 speech samples */
  float fhist[3][kNfeat]; /* last 3 feature frames */
  float prev_re[kNbin],
      prev_im[kNbin]; /* previous spectrum, for the phase advance */
  float* e3;          /* 3 frames of edim for the stride-3 conv */

  /* decoder */
  const float *d_inp, *d_inpb, *d_up, *d_upb, *d_nw, *d_nb, *d_out, *d_outb;
  Block *db1, *db2;
  float dhist[3][3 * kNv];
  float ola[kAwin];
  int d_skip; /* hops still to drop at the start */
  /* harmonic source (weight file version 3) */
  int harm;
  const float *d_pit, *d_pitb, *d_hout, *d_houtb, *d_voi, *d_voib;
  uint32_t rng;        /* phases of the noise part in voiced frames */
  float* hq;           /* 2 * kNbin gains, then kPbins pitch scores */
  float srcbuf[kAwin]; /* last 640 samples of the source */
  double src_ph;       /* phase of the fundamental */
  float src_prev;      /* pitch of the previous frame, Hz; < 0 at the start */

  /* receiver tables */
  const float* bank; /* kNbank x kNc x kNc complex */

  /* transmitter */
  Cpx pilot[2][kNc], eoo[kNc]; /* frame pilots; end-of-transmission symbol */
  float fir[kTxTaps], firhist[kTxTaps];
  float carry[kNwin];
  float sbuf[kMondrianSpeechFrame];
  int sfill, tx_sym, tx_frame, id_on, id_pos;
  float id_bits[kIdBlock];

  void* rx; /* receiver state (rx.inc) */
};

static const int kSlot0[kNslot] = {5, 20, 35};
static int SlotCarrier(int j, int i) { return kSlot0[i] + 3 * j; }
static int IsSlot(int j, int k) {
  for (int i = 0; i < kNslot; i++)
    if (SlotCarrier(j, i) == k) return 1;
  return 0;
}

/* ---------------------------------------------------------------- encoder */
static void EncReset(Mondrian* m) {
  memset(m->abuf, 0, sizeof m->abuf);
  memset(m->fhist, 0, sizeof m->fhist);
  memset(m->prev_re, 0, sizeof m->prev_re);
  memset(m->prev_im, 0, sizeof m->prev_im);
  for (int i = 0; i < m->en1; i++)
    memset(m->eb1[i].hist, 0, sizeof(float) * kDwk * m->edim);
  for (int i = 0; i < m->en2; i++)
    memset(m->eb2[i].hist, 0, sizeof(float) * kDwk * m->edim);
}

void MondrianEncodeFrame(Mondrian* m, const float* speech, float* sym) {
  int d = m->edim;
  Cpx tin[kAwin], tout[kAwin];
  float* x = m->scratch + 3 * (size_t)m->big * (m->mult + 2);
  for (int h = 0; h < kRatio; h++) {
    memmove(m->abuf, m->abuf + kHop, sizeof(float) * (kAwin - kHop));
    memcpy(m->abuf + kAwin - kHop, speech + h * kHop, sizeof(float) * kHop);
    for (int i = 0; i < kAwin; i++) {
      tin[i].re = m->abuf[i] * m->win[i];
      tin[i].im = 0;
    }
    FftFwd(&m->f640, tin, tout);
    memmove(m->fhist[0], m->fhist[1], sizeof(float) * 2 * kNfeat);
    for (int k = 0; k < kNbin; k++) {
      static const float kRc[4] = {1, 0, -1, 0},
                         kRs[4] = {0, 1, 0,
                                   -1}; /* centre advance: k * 90 degrees */
      float re = tout[k].re, im = tout[k].im;
      m->fhist[2][k] = logf(sqrtf(re * re + im * im + 1e-9f) + 1e-2f);
      /* phase advance since the previous frame, minus the bin centre's */
      float ur = re * m->prev_re[k] + im * m->prev_im[k],
            ui = im * m->prev_re[k] - re * m->prev_im[k];
      float vr = ur * kRc[k & 3] + ui * kRs[k & 3],
            vi = ui * kRc[k & 3] - ur * kRs[k & 3];
      float a = sqrtf(vr * vr + vi * vi + 1e-12f) + 1e-4f;
      m->fhist[2][kNbin + k] = vr / a;
      m->fhist[2][2 * kNbin + k] = vi / a;
      m->prev_re[k] = re;
      m->prev_im[k] = im;
    }
    for (int t = 0; t < 3; t++)
      Matvec(m->e_inp + (size_t)t * d * kNfeat, t == 0 ? m->e_inpb : NULL,
             m->fhist[t], x, d, kNfeat);
    for (int i = 0; i < m->en1; i++) BlockStep(&m->eb1[i], x, m->scratch);
    memcpy(m->e3 + (size_t)h * d, x, sizeof(float) * d);
  }
  for (int t = 0; t < kRatio; t++)
    Matvec(m->e_down + (size_t)t * d * d, t == 0 ? m->e_downb : NULL,
           m->e3 + (size_t)t * d, x, d, d);
  for (int i = 0; i < m->en2; i++) BlockStep(&m->eb2[i], x, m->scratch);
  Layernorm(m->e_nw, m->e_nb, x, m->scratch, d);
  Matvec(m->e_out, m->e_outb, m->scratch, sym, 2 * kNv, d);
}

/* ---------------------------------------------------------------- decoder */
enum { kPbins = 181 }; /* pitch classes, 20 cents apart from 55 Hz */
static const float kPstep = (1.0f / 60);
static const float kLf0Min = 5.7813597f; /* log2(55) */
static const float kSrcTop = 7600.0f;
enum { kSrcNh = 138 }; /* harmonics at the lowest pitch */

/* Pitch from the class scores: best class, refined by the weighted mean of
 * the classes within 4 of it. Returns Hz. */
static float PitchOf(const float* s) {
  int b = 0;
  for (int i = 1; i < kPbins; i++)
    if (s[i] > s[b]) b = i;
  int lo = b - 4 < 0 ? 0 : b - 4, hi = b + 4 > kPbins - 1 ? kPbins - 1 : b + 4;
  float sw = 0, sx = 0;
  for (int i = lo; i <= hi; i++) {
    float w = expf(s[i] - s[b]);
    sw += w;
    sx += w * (kLf0Min + kPstep * (float)i);
  }
  return exp2f(sx / sw);
}

/* One hop of the harmonic source at pitch f0 (gliding from the previous
 * frame's pitch), then its windowed spectrum over the last 640 samples. */
static void SourceStep(Mondrian* m, float f0, Cpx* e_spec) {
  Cpx tm[kAwin];
  float prev = m->src_prev < 0 ? f0 : m->src_prev;
  memmove(m->srcbuf, m->srcbuf + kHop, sizeof(float) * (kAwin - kHop));
  for (int i = 0; i < kHop; i++) {
    float fs = prev + (f0 - prev) * (float)(i + 1) / kHop;
    m->src_ph += 2.0 * M_PI * fs / 16000.0;
    if (m->src_ph >= 2.0 * M_PI) m->src_ph -= 2.0 * M_PI;
    int nh = 0;
    while (nh < kSrcNh && (float)(nh + 1) * fs < kSrcTop) nh++;
    /* sum of cos(k ph), k = 1..nh, by rotating a unit vector */
    double c1 = cos(m->src_ph), s1 = sin(m->src_ph), c = 1, sn = 0, acc = 0;
    for (int k = 1; k <= nh; k++) {
      double t = c * c1 - sn * s1;
      sn = sn * c1 + c * s1;
      c = t;
      acc += c;
    }
    m->srcbuf[kAwin - kHop + i] =
        (float)acc * (4.0f / kAwin); /* a steady partial peaks at 1 */
  }
  m->src_prev = f0;
  for (int i = 0; i < kAwin; i++) {
    tm[i].re = m->srcbuf[i] * m->win[i];
    tm[i].im = 0;
  }
  FftFwd(&m->f640, tm, e_spec);
}

static void DecReset(Mondrian* m) {
  memset(m->srcbuf, 0, sizeof m->srcbuf);
  m->src_ph = 0;
  m->src_prev = -1;
  m->rng = 1;
  memset(m->dhist, 0, sizeof m->dhist);
  memset(m->ola, 0, sizeof m->ola);
  m->d_skip = kAwin / kHop - 1;
  for (int i = 0; i < m->dn1; i++)
    memset(m->db1[i].hist, 0, sizeof(float) * kDwk * m->ddim);
  for (int i = 0; i < m->dn2; i++)
    memset(m->db2[i].hist, 0, sizeof(float) * kDwk * m->ddim2);
}

int MondrianDecodeFrame(Mondrian* m, const float* sym, const float* csi,
                        float* out) {
  int d = m->ddim, d2 = m->ddim2, nout = 0;
  float* x = m->scratch + 3 * (size_t)m->big * (m->mult + 2);
  float *lat = x + m->big, *o = lat + m->big;
  Cpx spec[kAwin], tm[kAwin];
  memmove(m->dhist[0], m->dhist[1], sizeof(float) * 2 * 3 * kNv);
  memcpy(m->dhist[2], sym, sizeof(float) * 2 * kNv);
  for (int i = 0; i < kNv; i++) m->dhist[2][2 * kNv + i] = 0.5f * csi[i];
  for (int t = 0; t < 3; t++)
    Matvec(m->d_inp + (size_t)t * d * 3 * kNv, t == 0 ? m->d_inpb : NULL,
           m->dhist[t], lat, d, 3 * kNv);
  for (int i = 0; i < m->dn1; i++) BlockStep(&m->db1[i], lat, m->scratch);
  for (int h = 0; h < kRatio; h++) {
    Matvec(m->d_up + (size_t)h * d2 * d, m->d_upb, lat, x, d2, d);
    for (int i = 0; i < m->dn2; i++) BlockStep(&m->db2[i], x, m->scratch);
    Layernorm(m->d_nw, m->d_nb, x, m->scratch, d2);
    Matvec(m->d_out, m->d_outb, m->scratch, o, 2 * kNbin, d2);
    /* Voiced frame (weight file version 3): harmonics from the source,
     * and the first head keeps its magnitudes but gets random phases, so
     * it adds noise only. Unvoiced: the first head alone. */
    float vs = 0;
    int voiced = 0;
    if (m->harm) {
      Matvec(m->d_voi, m->d_voib, m->scratch, &vs, 1, d2);
      voiced = vs > 0;
    }
    for (int k = 0; k < kNbin; k++) {
      float mag = expf(o[k] > 7.0f ? 7.0f : o[k]) - 1e-2f, ph = o[kNbin + k];
      if (voiced && m->rng) {
        m->rng = m->rng * 1664525u + 1013904223u;
        if (!m->rng) m->rng = 1;
        ph += (float)(m->rng >> 8) * (float)(2.0 * M_PI / 16777216.0);
      }
      spec[k].re = mag * cosf(ph);
      spec[k].im = mag * sinf(ph);
    }
    if (m->harm) {
      Cpx e_spec[kAwin];
      float* q = m->hq;
      Matvec(m->d_pit, m->d_pitb, m->scratch, q + 2 * kNbin, kPbins, d2);
      SourceStep(m, PitchOf(q + 2 * kNbin),
                 e_spec); /* always: keeps the phase running */
      if (voiced) {
        Matvec(m->d_hout, m->d_houtb, m->scratch, q, 2 * kNbin, d2);
        for (int k = 0; k < kNbin; k++) {
          float g = expf(q[k] > 7.0f ? 7.0f : q[k]) - 1e-2f;
          float gr = g * cosf(q[kNbin + k]), gi = g * sinf(q[kNbin + k]);
          spec[k].re += gr * e_spec[k].re - gi * e_spec[k].im;
          spec[k].im += gr * e_spec[k].im + gi * e_spec[k].re;
        }
      }
    }
    spec[0].im = 0;
    spec[kAwin / 2].im = 0;
    for (int k = 1; k < kAwin / 2; k++) {
      spec[kAwin - k].re = spec[k].re;
      spec[kAwin - k].im = -spec[k].im;
    }
    FftInv(&m->f640, spec, tm);
    for (int i = 0; i < kAwin; i++)
      m->ola[i] += tm[i].re * m->win[i] * (0.5f / kAwin);
    if (m->d_skip > 0)
      m->d_skip--;
    else {
      memcpy(out + nout, m->ola, sizeof(float) * kHop);
      nout += kHop;
    }
    memmove(m->ola, m->ola + kHop, sizeof(float) * (kAwin - kHop));
    memset(m->ola + kAwin - kHop, 0, sizeof(float) * kHop);
  }
  return nout;
}

void MondrianDecoderNoise(Mondrian* m, int on) { m->rng = on ? 1 : 0; }

/* ------------------------------------------------------------ station ID */
static const char kA1[] = " 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
static const char kA4[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ";
static const int8_t kIdSync[12] = {1, 1, 1, 0, 0, 0, 1, 0, 0, 1, 0, 1};
enum { kIdInfo = 43 };
enum { kIdCrc = 11 };
enum { kIdK = (kIdInfo + kIdCrc) };

static int IdxOf(const char* alpha, char c) {
  const char* p = strchr(alpha, c);
  return (p && c) ? (int)(p - alpha) : -1;
}

static long PackCall(const char* call) {
  char c[8] = "      ";
  char u[16];
  int n = 0;
  for (; call[n] && n < 15; n++)
    u[n] = (char)((call[n] >= 'a' && call[n] <= 'z') ? call[n] - 32 : call[n]);
  u[n] = 0;
  int off;
  if (n >= 3 && u[2] >= '0' && u[2] <= '9')
    off = 0;
  else if (n >= 2 && u[1] >= '0' && u[1] <= '9')
    off = 1;
  else
    return -1;
  if (n + off > 6) return -1;
  memcpy(c + off, u, (size_t)n);
  int i0 = IdxOf(kA1, c[0]), i1 = IdxOf(kA1 + 1, c[1]),
      i2 = IdxOf(kA1 + 1, c[2]);
  if (i0 < 0 || i1 < 0 || i2 < 0 || i2 > 9) return -1;
  long v = ((long)i0 * 36 + i1) * 10 + i2;
  for (int i = 3; i < 6; i++) {
    int a = IdxOf(kA4, c[i]);
    if (a < 0) return -1;
    v = v * 27 + a;
  }
  return v;
}

static void UnpackCall(long v, char* out) {
  char s[7];
  for (int i = 5; i >= 3; i--) {
    s[i] = kA4[v % 27];
    v /= 27;
  }
  s[2] = (char)('0' + v % 10);
  v /= 10;
  s[1] = kA1[1 + v % 36];
  v /= 36;
  s[0] = v < 37 ? kA1[v] : '?';
  s[6] = 0;
  int a = 0, b = 5;
  while (s[a] == ' ') a++;
  while (b > a && s[b] == ' ') b--;
  memcpy(out, s + a, (size_t)(b - a + 1));
  out[b - a + 1] = 0;
}

static int PackGrid(const char* g) {
  if (!g || strlen(g) < 4) return 32400;
  int a = (g[0] | 32) - 'a', b = (g[1] | 32) - 'a';
  if (a < 0 || a > 17 || b < 0 || b > 17 || g[2] < '0' || g[2] > '9' ||
      g[3] < '0' || g[3] > '9')
    return 32400;
  return (a * 18 + b) * 100 + (g[2] - '0') * 10 + (g[3] - '0');
}

static void UnpackGrid(int v, char* out) {
  if (v >= 32400) {
    out[0] = 0;
    return;
  }
  out[0] = (char)('A' + v / 1800);
  out[1] = (char)('A' + v / 100 % 18);
  out[2] = (char)('0' + v % 100 / 10);
  out[3] = (char)('0' + v % 10);
  out[4] = 0;
}

static int IdCrc(const int8_t* bits, int n) {
  int r = 0;
  for (int i = 0; i < n; i++) {
    r ^= bits[i] << (kIdCrc - 1);
    r = (r & (1 << (kIdCrc - 1))) ? ((r << 1) ^ 0x385) : (r << 1);
    r &= (1 << kIdCrc) - 1;
  }
  return r ^ 0x5A5; /* so that all zeros (idle) is not a valid block */
}

static int Parity(int v) {
  int p = 0;
  while (v) {
    p ^= v & 1;
    v >>= 1;
  }
  return p;
}

int MondrianTxSetId(Mondrian* m, const char* call, const char* grid) {
  m->id_on = 0;
  m->id_pos = 0;
  if (!call || !call[0]) return 0;
  long c = PackCall(call);
  if (c < 0) return -1;
  int g = PackGrid(grid);
  int8_t info[kIdK], cw[kIdBlock];
  for (int i = 0; i < 28; i++) info[i] = (int8_t)((c >> (27 - i)) & 1);
  for (int i = 0; i < 15; i++) info[28 + i] = (int8_t)((g >> (14 - i)) & 1);
  int r = IdCrc(info, kIdInfo);
  for (int i = 0; i < kIdCrc; i++)
    info[kIdInfo + i] = (int8_t)((r >> (kIdCrc - 1 - i)) & 1);
  memcpy(cw, kIdSync, 12);
  int state = 0;
  for (int i = kIdK - 6; i < kIdK; i++) state = ((state << 1) | info[i]) & 0x3F;
  for (int i = 0; i < kIdK; i++) {
    int reg = (state << 1) | info[i];
    cw[12 + 2 * i] = (int8_t)Parity(reg & 0133);
    cw[12 + 2 * i + 1] = (int8_t)Parity(reg & 0171);
    state = reg & 0x3F;
  }
  for (int i = 0; i < kIdBlock; i++)
    m->id_bits[(i * 49) % kIdBlock] = 1.0f - 2.0f * cw[i];
  m->id_on = 1;
  return 0;
}

/* ------------------------------------------------------------ transmitter */
static double BesselI0(double x) {
  double s = 1, t = 1;
  for (int k = 1; k < 40; k++) {
    t *= (x / (2 * k)) * (x / (2 * k));
    s += t;
  }
  return s;
}

static void TxTables(Mondrian* m) {
  for (int r = 0; r < 2; r++)
    for (int k = 0; k < kNc; k++) {
      double ph = (r ? 1.0 : -1.0) * M_PI * k * (k + 1) / kNc;
      m->pilot[r][k].re = (float)cos(ph);
      m->pilot[r][k].im = (float)sin(ph);
    }
  for (int k = 0; k < kNc; k++) { /* Zadoff-Chu root 2 */
    double ph = -2.0 * M_PI * k * (k + 1) / kNc;
    m->eoo[k].re = (float)cos(ph);
    m->eoo[k].im = (float)sin(ph);
  }
  const double lo = 235.0, hi = 2765.0, beta = 2.4;
  for (int i = 0; i < kTxTaps; i++) {
    double n = i - (kTxTaps - 1) / 2.0, a = 2.0 * i / (kTxTaps - 1) - 1.0;
    double sh =
        n == 0 ? 2 * hi / kFs : sin(2 * M_PI * hi / kFs * n) / (M_PI * n);
    double sl =
        n == 0 ? 2 * lo / kFs : sin(2 * M_PI * lo / kFs * n) / (M_PI * n);
    m->fir[i] =
        (float)((sh - sl) * BesselI0(beta * sqrt(1 - a * a)) / BesselI0(beta));
  }
}

void MondrianTxReset(Mondrian* m) {
  EncReset(m);
  memset(m->firhist, 0, sizeof m->firhist);
  memset(m->carry, 0, sizeof m->carry);
  m->sfill = m->tx_sym = m->tx_frame = 0;
  m->id_pos = 0;
}

static void Normalize(Cpx* x_spec, int n) {
  float p = 0;
  for (int k = 0; k < n; k++)
    p += x_spec[k].re * x_spec[k].re + x_spec[k].im * x_spec[k].im;
  float g = 1.0f / sqrtf(p / n + 1e-9f);
  for (int k = 0; k < n; k++) {
    x_spec[k].re *= g;
    x_spec[k].im *= g;
  }
}

/* Unit power, then clip the envelope and drop the splatter, repeated. */
static void Shape(Mondrian* m, Cpx* x_spec) {
  Cpx f_spec[kNbig], x[kNbig];
  const float clip = powf(10.0f, kClipDb / 20.0f), s = 1.0f / sqrtf((float)kNc);
  Normalize(x_spec, kNc);
  for (int it = 0; it < kClipIters; it++) {
    memset(f_spec, 0, sizeof f_spec);
    memcpy(f_spec + kK0, x_spec, sizeof(Cpx) * kNc);
    FftInv(&m->f640, f_spec, x);
    for (int i = 0; i < kNbig; i++) {
      x[i].re *= s;
      x[i].im *= s;
      float mag = sqrtf(x[i].re * x[i].re + x[i].im * x[i].im);
      if (mag > clip) {
        x[i].re *= clip / mag;
        x[i].im *= clip / mag;
      }
    }
    FftFwd(&m->f640, x, f_spec);
    memcpy(x_spec, f_spec + kK0, sizeof(Cpx) * kNc);
    Normalize(x_spec, kNc);
  }
}

/* One OFDM symbol -> 192 modem samples (prefix, taper, band-pass). */
static int EmitSymbol(Mondrian* m, const Cpx* x_spec, float* out) {
  Cpx f_spec[kNfft], x[kNfft];
  float ext[kNcp + kNfft + kNwin];
  const float s = 1.0f / sqrtf((float)kNc);
  memset(f_spec, 0, sizeof f_spec);
  memcpy(f_spec + kK0, x_spec, sizeof(Cpx) * kNc);
  FftInv(&m->f160, f_spec, x);
  for (int i = 0; i < kNcp; i++) ext[i] = x[kNfft - kNcp + i].re * s;
  for (int i = 0; i < kNfft; i++) ext[kNcp + i] = x[i].re * s;
  for (int i = 0; i < kNwin; i++) ext[kNcp + kNfft + i] = x[i].re * s;
  for (int i = 0; i < kNwin; i++) {
    float r = 0.5f - 0.5f * cosf((float)M_PI * (i + 0.5f) / kNwin);
    ext[i] = ext[i] * r + m->carry[i];
    m->carry[i] = ext[kNcp + kNfft + i] * (1.0f - r);
  }
  for (int i = 0; i < kNsym; i++) {
    memmove(m->firhist, m->firhist + 1, sizeof(float) * (kTxTaps - 1));
    m->firhist[kTxTaps - 1] = ext[i];
    out[i] = kTxGain * Dot(m->fir, m->firhist, kTxTaps);
  }
  return kNsym;
}

static int TxLatent(Mondrian* m, const float* sym, float* out) {
  Cpx x_spec[kNc], v[kNv];
  int n = 0, j = m->tx_sym;
  if (j == 0) n += EmitSymbol(m, m->pilot[m->tx_frame & 1], out);
  for (int i = 0; i < kNv; i++) {
    v[i].re = sym[2 * i];
    v[i].im = sym[2 * i + 1];
  }
  Normalize(v, kNv);
  for (int k = 0, i = 0; k < kNc; k++)
    if (!IsSlot(j, k)) x_spec[k] = v[i++];
  for (int i = 0; i < kNslot; i++) {
    int b = (i + j) % kNslot;
    float bit = m->id_on ? m->id_bits[(m->id_pos + b) % kIdBlock] : 1.0f;
    x_spec[SlotCarrier(j, i)].re = bit;
    x_spec[SlotCarrier(j, i)].im = 0;
  }
  Shape(m, x_spec);
  n += EmitSymbol(m, x_spec, out + n);
  if (++m->tx_sym == kNd) {
    m->tx_sym = 0;
    m->tx_frame++;
    m->id_pos = (m->id_pos + kNslot) % kIdBlock;
  }
  return n;
}

int MondrianTx(Mondrian* m, const float* speech, int n, float* out) {
  int nout = 0;
  float sym[2 * kNv];
  while (n > 0) {
    int take_n = kMondrianSpeechFrame - m->sfill;
    if (take_n > n) take_n = n;
    memcpy(m->sbuf + m->sfill, speech, sizeof(float) * (size_t)take_n);
    m->sfill += take_n;
    speech += take_n;
    n -= take_n;
    if (m->sfill == kMondrianSpeechFrame) {
      MondrianEncodeFrame(m, m->sbuf, sym);
      nout += TxLatent(m, sym, out + nout);
      m->sfill = 0;
    }
  }
  return nout;
}

int MondrianTxEnd(Mondrian* m, float* out) {
  int nout = 0;
  float zero[kMondrianSpeechFrame] = {0};
  if (m->sfill)
    nout += MondrianTx(m, zero, kMondrianSpeechFrame - m->sfill, out);
  while (m->tx_sym)
    nout += MondrianTx(m, zero, kMondrianSpeechFrame, out + nout);
  nout += EmitSymbol(m, m->pilot[m->tx_frame & 1], out + nout);
  nout += EmitSymbol(m, m->eoo, out + nout); /* end marker, sent twice */
  nout += EmitSymbol(m, m->eoo, out + nout);
  for (int i = 0; i < kNwin + kTxTaps - 1;
       i++) { /* taper tail and filter tail */
    memmove(m->firhist, m->firhist + 1, sizeof(float) * (kTxTaps - 1));
    m->firhist[kTxTaps - 1] = i < kNwin ? m->carry[i] : 0;
    out[nout++] = kTxGain * Dot(m->fir, m->firhist, kTxTaps);
  }
  memset(m->carry, 0, sizeof m->carry);
  return nout;
}

/* --------------------------------------------------------------- receiver */
#include "rx.inc"

/* ------------------------------------------------------------- open/close */
/* Version 4 of the weights file: the same numbers as version 3, but as tables
 * of rows, columns and bits (int32). 32 bits: floats. 8 bits: one float scale
 * per row, then the rows as signed bytes. Version 5 (Mondrian Lite): the same
 * with one more number in the header, the decoder's width at 100 frames/s. */
static int ReadTables(FILE* f, float* w, size_t n) {
  while (n) {
    int32_t t[3];
    if (fread(t, 4, 3, f) != 3 || t[0] < 1 || t[1] < 1 ||
        (size_t)t[0] > n / (size_t)t[1])
      return 0;
    size_t rows = (size_t)t[0], cols = (size_t)t[1], k = rows * cols;
    if (t[2] == 32) {
      if (fread(w, sizeof(float), k, f) != k) return 0;
    } else if (t[2] == 8) {
      float* scale = malloc(rows * sizeof(float));
      int8_t* q = malloc(k);
      int ok = scale && q && fread(scale, sizeof(float), rows, f) == rows &&
               fread(q, 1, k, f) == k;
      for (size_t r = 0; ok && r < rows; r++)
        for (size_t c = 0; c < cols; c++)
          w[r * cols + c] = scale[r] * q[r * cols + c];
      free(scale);
      free(q);
      if (!ok) return 0;
    } else
      return 0;
    w += k;
    n -= k;
  }
  return 1;
}
Mondrian* MondrianOpen(const char* path) {
  FILE* f = fopen(path, "rb");
  if (!f) return NULL;
  int32_t hdr[9], d2 = 0;
  if (fread(hdr, 4, 9, f) != 9 || memcmp(hdr, "MDRN", 4) || hdr[1] < 2 ||
      hdr[1] > 5 || (hdr[1] == 5 && (fread(&d2, 4, 1, f) != 1 || d2 < 1))) {
    fclose(f);
    return NULL;
  }
  Mondrian* m = calloc(1, sizeof *m);
  m->edim = hdr[2];
  m->en1 = hdr[3];
  m->en2 = hdr[4];
  m->ddim = hdr[5];
  m->dn1 = hdr[6];
  m->dn2 = hdr[7];
  m->mult = hdr[8];
  m->ddim2 = d2 ? d2 : m->ddim;
  m->harm = hdr[1] >= 3;
  m->big = m->edim > m->ddim ? m->edim : m->ddim;
  if (m->ddim2 > m->big) m->big = m->ddim2;
  size_t eb = (size_t)m->edim * (kDwk + 5) +
              2 * (size_t)m->edim * m->edim * m->mult +
              (size_t)m->edim * m->mult;
  size_t db = (size_t)m->ddim * (kDwk + 5) +
              2 * (size_t)m->ddim * m->ddim * m->mult +
              (size_t)m->ddim * m->mult;
  size_t db2 = (size_t)m->ddim2 * (kDwk + 5) +
               2 * (size_t)m->ddim2 * m->ddim2 * m->mult +
               (size_t)m->ddim2 * m->mult;
  size_t n = (size_t)3 * m->edim * kNfeat + m->edim +
             (size_t)(m->en1 + m->en2) * eb + (size_t)3 * m->edim * m->edim +
             m->edim + 2 * (size_t)m->edim + (size_t)2 * kNv * m->edim +
             2 * kNv + (size_t)3 * m->ddim * 3 * kNv + m->ddim +
             (size_t)m->dn1 * db + (size_t)m->dn2 * db2 +
             (size_t)3 * m->ddim2 * m->ddim + m->ddim2 + 2 * (size_t)m->ddim2 +
             (size_t)2 * kNbin * m->ddim2 + 2 * kNbin +
             (m->harm ? (size_t)(kPbins + 2 * kNbin + 1) * (m->ddim2 + 1) : 0) +
             (size_t)kNbank * kNc * kNc * 2;
  m->weights = malloc(n * sizeof(float));
  if (!m->weights ||
      !(hdr[1] >= 4 ? ReadTables(f, m->weights, n)
                    : fread(m->weights, sizeof(float), n, f) == n)) {
    fclose(f);
    free(m->weights);
    free(m);
    return NULL;
  }
  fclose(f);
  const float* p = m->weights;
  int e = m->edim, d = m->ddim, dd = m->ddim2;
  m->e_inp = Take(&p, (size_t)3 * e * kNfeat);
  m->e_inpb = Take(&p, e);
  m->eb1 = calloc((size_t)m->en1, sizeof(Block));
  for (int i = 0; i < m->en1; i++) BlockInit(&m->eb1[i], &p, e, m->mult);
  m->e_down = Take(&p, (size_t)3 * e * e);
  m->e_downb = Take(&p, e);
  m->eb2 = calloc((size_t)m->en2, sizeof(Block));
  for (int i = 0; i < m->en2; i++) BlockInit(&m->eb2[i], &p, e, m->mult);
  m->e_nw = Take(&p, e);
  m->e_nb = Take(&p, e);
  m->e_out = Take(&p, (size_t)2 * kNv * e);
  m->e_outb = Take(&p, 2 * kNv);
  m->d_inp = Take(&p, (size_t)3 * d * 3 * kNv);
  m->d_inpb = Take(&p, d);
  m->db1 = calloc((size_t)m->dn1, sizeof(Block));
  for (int i = 0; i < m->dn1; i++) BlockInit(&m->db1[i], &p, d, m->mult);
  m->d_up = Take(&p, (size_t)3 * dd * d);
  m->d_upb = Take(&p, dd);
  m->db2 = calloc((size_t)m->dn2, sizeof(Block));
  for (int i = 0; i < m->dn2; i++) BlockInit(&m->db2[i], &p, dd, m->mult);
  m->d_nw = Take(&p, dd);
  m->d_nb = Take(&p, dd);
  m->d_out = Take(&p, (size_t)2 * kNbin * dd);
  m->d_outb = Take(&p, 2 * kNbin);
  if (m->harm) {
    m->d_pit = Take(&p, (size_t)kPbins * dd);
    m->d_pitb = Take(&p, kPbins);
    m->d_hout = Take(&p, (size_t)2 * kNbin * dd);
    m->d_houtb = Take(&p, 2 * kNbin);
    m->d_voi = Take(&p, dd);
    m->d_voib = Take(&p, 1);
  }
  m->hq = calloc(2 * kNbin + kPbins, sizeof(float));
  m->bank = Take(&p, (size_t)kNbank * kNc * kNc * 2);
  m->scratch = calloc(
      (size_t)3 * m->big * (m->mult + 2) + 3 * (size_t)m->big + 2 * kNbin,
      sizeof(float));
  m->e3 = calloc((size_t)3 * e, sizeof(float));
  FftInit(&m->f160, kNfft);
  FftInit(&m->f640, kAwin);
  for (int i = 0; i < kAwin; i++)
    m->win[i] = (float)(0.5 - 0.5 * cos(2.0 * M_PI * i / kAwin));
  TxTables(m);
  MondrianTxReset(m);
  DecReset(m);
  RxOpen(m);
  return m;
}

void MondrianClose(Mondrian* m) {
  if (!m) return;
  RxClose(m);
  for (int i = 0; i < m->en1; i++) free(m->eb1[i].hist);
  for (int i = 0; i < m->en2; i++) free(m->eb2[i].hist);
  for (int i = 0; i < m->dn1; i++) free(m->db1[i].hist);
  for (int i = 0; i < m->dn2; i++) free(m->db2[i].hist);
  free(m->eb1);
  free(m->eb2);
  free(m->db1);
  free(m->db2);
  FftFree(&m->f160);
  FftFree(&m->f640);
  free(m->hq);
  free(m->scratch);
  free(m->e3);
  free(m->weights);
  free(m);
}
