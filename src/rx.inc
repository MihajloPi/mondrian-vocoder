/* Mondrian receiver: streaming acquisition, tracking, equalizer, station ID.
 * Included by mondrian.c. */

enum { kRxTaps = 65 };
enum { kRxCap = (40 * kFrame) }; /* complex sample buffer */
static const double kDfHz = 50.0;
#ifndef MONDRIAN_RX_RETUNE_ON
#define MONDRIAN_RX_RETUNE_ON 1
#endif
enum { kRetuneOn = MONDRIAN_RX_RETUNE_ON };
#ifndef MONDRIAN_RX_RETUNE_SIGN
#define MONDRIAN_RX_RETUNE_SIGN 1
#endif
enum { kRetuneSign = MONDRIAN_RX_RETUNE_SIGN };
enum { kAcqFrames = 8 }; /* longest acquisition window, 0.96 s */
/* A new signal is looked for in windows of 2, 4 and 8 frames. The short ones
 * find a good signal quickly; they see fewer pilots, so noise alone reaches
 * higher, and they need a higher peak to be believed. */
enum { kAcqStep = (kFrame / 2) }; /* look every 60 ms while unlocked */
#ifndef MONDRIAN_RX_ACQ_T2
#define MONDRIAN_RX_ACQ_T2 18.0f
#endif
static const float kAcqT2 = MONDRIAN_RX_ACQ_T2;
/* While locked the receiver keeps looking with the shortest window. A strong
 * signal whose frames start somewhere else, seen twice running, is a new
 * transmission (the old one was cut off without its end marker): move to it. */
enum {
  kJumpTol = 48
}; /* samples: closer than this is the signal we already have */
/* A lock from a short window rests on one pair of pilots, and with fading
 * paths a few ms apart that can put the frequency a carrier or more off. So
 * the long window is run again once it fits inside the new signal, and if it
 * disagrees about the frequency, it wins. */
enum { kVerifyTries = 8 };
#ifndef MONDRIAN_RX_ACQ_T4
#define MONDRIAN_RX_ACQ_T4 12.0f
#endif
static const float kAcqT4 = MONDRIAN_RX_ACQ_T4;
enum { kPeriod = (2 * kFrame) };
enum { kAdv = 4 };         /* FFT window starts 0.5 ms early */
enum { kLostFrames = 12 }; /* frames of no signal before giving up */
static const float kKappa = ((kNfft / (float)kNc) / 50.0f);
static const float kEsn0PerSnr = (3000.0f * kNfft / kFs / kNc);

typedef struct {
  Cpx fir[kRxTaps];
  float hist[kRxTaps];
  Cpx* buf;  /* band-passed analytic signal */
  long base; /* absolute index of buf[0] */
  int len;
  Cpx ptime[2][kNfft]; /* pilots in the time domain */
  float* metric;       /* 2 x kPeriod */

  int sync, lost, frame, have_prev;
  float pilot;      /* latest pilot alone: signal over noise, linear */
  float usual, vol; /* see RxGate() */
  int gone, silent, mute;
  long fstart; /* absolute index where the current frame starts */
  long last_search;
  int searches;
  /* a search window may not start before this: older signal is spent */
  long fresh;
  long last_probe, cand_fstart, prev_cand;
  double cand_fo;
  int probe_n;
  long verify_at; /* run the long window again once the buffer reaches this */
  int verify_left;
  double fo, nco_ph;
  long nco_n;
  float s2, sig;
  Cpx h_prev[kNc];
  float prof[64]; /* smoothed delay profile, taps -12..51 */
  /* the same, unsmoothed, taps -40..23: is there a path before the window? */
  float early[64];
  int early_n;
  int slip_votes, ended, bad, bad_n, cp_n, far;
  double cp_re, cp_im, cp_last;
  float prof2[2][64]; /* delay profile seen by each pilot chirp */

  float id_acc[kIdBlock];
  long id_n;
  /* newest soft bits of the slow data channel, as a ring */
  float data_hist[kMondrianDataHist];
  /* delay profile of the latest pilot alone */
  float prof_now[kMondrianImpulsePoints];
  /* last search: pilot correlation across one frame pair */
  float acq[kMondrianSearchPoints];
  long acq_serial;
  char call[12], grid[8];
  float scope[kNd * kNc * 2]; /* last frame's equalized symbols */
  float car_snr[kNc];         /* per-carrier SNR, dB */
} Receiver;

static void RxOpen(Mondrian* m) {
  Receiver* r = calloc(1, sizeof *r);
  m->rx = r;
  r->buf = malloc(sizeof(Cpx) * kRxCap);
  r->metric = malloc(sizeof(float) * 2 * kPeriod);
  /* complex band-pass centred on 1500 Hz, +-1450 Hz: analytic signal */
  for (int i = 0; i < kRxTaps; i++) {
    double n = i - (kRxTaps - 1) / 2.0, a = 2.0 * i / (kRxTaps - 1) - 1.0,
           fc = 1450.0;
    double lp =
        n == 0 ? 2 * fc / kFs : sin(2 * M_PI * fc / kFs * n) / (M_PI * n);
    lp *= BesselI0(3.0 * sqrt(1 - a * a)) / BesselI0(3.0);
    r->fir[i].re = (float)(2 * lp * cos(2 * M_PI * 1500.0 / kFs * n));
    r->fir[i].im = (float)(2 * lp * sin(2 * M_PI * 1500.0 / kFs * n));
  }
  for (int root = 0; root < 2; root++) {
    Cpx f_spec[kNfft];
    memset(f_spec, 0, sizeof f_spec);
    memcpy(f_spec + kK0, m->pilot[root], sizeof(Cpx) * kNc);
    FftInv(&m->f160, f_spec, r->ptime[root]);
  }
  MondrianRxReset(m);
}

static void RxClose(Mondrian* m) {
  Receiver* r = m->rx;
  free(r->buf);
  free(r->metric);
  free(r);
}

void MondrianRxReset(Mondrian* m) {
  Receiver* r = m->rx;
  memset(r->hist, 0, sizeof r->hist);
  r->base = 0;
  r->len = 0;
  r->sync = 0;
  r->lost = 0;
  r->last_search = 0;
  r->fresh = 0;
  r->searches = 0;
  r->last_probe = 0;
  r->probe_n = 0;
  r->verify_left = 0;
  r->id_n = 0;
  memset(r->id_acc, 0, sizeof r->id_acc);
  r->call[0] = r->grid[0] = 0;
  DecReset(m);
}

void MondrianRxStatus(const Mondrian* m, MondrianStatus* st) {
  const Receiver* r = m->rx;
  memset(st, 0, sizeof *st);
  st->sync = r->sync;
  st->freq_offset = (float)r->fo;
  st->snr_db =
      r->sync
          ? 10.0f * log10f(fmaxf((r->sig - r->s2) / r->s2, 1e-3f) / kEsn0PerSnr)
          : -99.0f;
  memcpy(st->callsign, r->call, sizeof st->callsign);
  memcpy(st->grid, r->grid, sizeof st->grid);
}

int MondrianRxScope(const Mondrian* m, float* iq, float* carrier_snr_db) {
  const Receiver* r = m->rx;
  if (!r->sync) return 0;
  if (iq) memcpy(iq, r->scope, sizeof r->scope);
  if (carrier_snr_db) memcpy(carrier_snr_db, r->car_snr, sizeof r->car_snr);
  return kNd * kNc;
}

int MondrianRxImpulse(const Mondrian* m, float* power) {
  const Receiver* r = m->rx;
  if (!r->sync) return 0;
  memcpy(power, r->prof_now, sizeof r->prof_now);
  return kMondrianImpulsePoints;
}

long MondrianRxSearch(const Mondrian* m, float* ratio) {
  const Receiver* r = m->rx;
  memcpy(ratio, r->acq, sizeof r->acq);
  return r->acq_serial;
}

long MondrianRxData(const Mondrian* m, float* soft, int n) {
  const Receiver* r = m->rx;
  if (n > kMondrianDataHist) n = kMondrianDataHist;
  if (n > r->id_n) n = (int)r->id_n;
  for (int i = 0; i < n; i++)
    soft[i] = r->data_hist[(r->id_n - n + i) % kMondrianDataHist];
  return r->id_n;
}

/* ------------------------------------------------------------ station ID */
static void IdViterbi(const float* llr, int8_t* bits) {
  enum { kN = kIdK, kWraps = 3, kNs = 64 };
  static int8_t back[kWraps * kN][kNs];
  float metric[kNs] = {0}, nm[kNs];
  for (int t = 0; t < kWraps * kN; t++) {
    float l0 = llr[2 * (t % kN)], l1 = llr[2 * (t % kN) + 1], best = -1e30f;
    for (int s = 0; s < kNs; s++) nm[s] = -1e30f;
    for (int s = 0; s < kNs; s++)
      for (int b = 0; b < 2; b++) {
        int reg = (s << 1) | b, ns = reg & 0x3F;
        float v = metric[s] + (Parity(reg & 0133) ? -l0 : l0) +
                  (Parity(reg & 0171) ? -l1 : l1);
        if (v > nm[ns]) {
          nm[ns] = v;
          back[t][ns] = (int8_t)s;
        }
      }
    for (int s = 0; s < kNs; s++)
      if (nm[s] > best) best = nm[s];
    for (int s = 0; s < kNs; s++) metric[s] = nm[s] - best;
  }
  int s = 0;
  for (int i = 1; i < kNs; i++)
    if (metric[i] > metric[s]) s = i;
  for (int t = kWraps * kN - 1; t >= 0; t--) {
    if (t >= kN && t < 2 * kN) bits[t - kN] = (int8_t)(s & 1);
    s = back[t][s];
  }
}

static void IdTry(Receiver* r) {
  float cw[kIdBlock], score[kIdBlock / 3];
  int8_t bits[kIdK];
  for (int a = 0; a < kIdBlock / 3; a++) {
    score[a] = 0;
    for (int i = 0; i < 12; i++)
      score[a] += r->id_acc[((i * 49) % kIdBlock + 3 * a) % kIdBlock] *
                  (1.0f - 2.0f * kIdSync[i]);
  }
  for (int tries = 0; tries < 6; tries++) {
    int a = 0;
    for (int i = 1; i < kIdBlock / 3; i++)
      if (score[i] > score[a]) a = i;
    score[a] = -1e30f;
    for (int i = 0; i < kIdBlock; i++)
      cw[i] = r->id_acc[((i * 49) % kIdBlock + 3 * a) % kIdBlock];
    IdViterbi(cw + 12, bits);
    int c = 0;
    for (int i = 0; i < kIdCrc; i++) c = (c << 1) | bits[kIdInfo + i];
    if (IdCrc(bits, kIdInfo) != c) continue;
    long call = 0;
    int grid = 0;
    for (int i = 0; i < 28; i++) call = (call << 1) | bits[i];
    for (int i = 0; i < 15; i++) grid = (grid << 1) | bits[28 + i];
    if (call >= 37L * 36 * 10 * 27 * 27 * 27) continue;
    UnpackCall(call, r->call);
    UnpackGrid(grid, r->grid);
    return;
  }
}

/* ------------------------------------------------------------ acquisition */
/* Search the last `frames` frames of the buffer for a pilot peak of at least
 * `thresh` times the mean. On success sets fstart (an even frame boundary
 * inside the window) and fo. */
static void RxCommit(Receiver* r, long fstart, double fo) {
  r->fo = fo;
  r->fstart = fstart;
  r->nco_n = r->fstart;
  r->nco_ph = 0;
  r->frame = 0;
  r->have_prev = 0;
  r->lost = 0;
  r->slip_votes = 0;
  r->ended = 0;
  r->bad = 0;
  r->cp_re = r->cp_im = 0;
  r->cp_n = 0;
  r->far = 0;
  r->s2 = 0;
  r->sig = 0;
  r->usual = 0;
  r->vol = 1;
  r->gone = r->silent = r->mute = 0;
  memset(r->prof, 0, sizeof r->prof);
  memset(r->prof2, 0, sizeof r->prof2);
  r->bad_n = 0;
  memset(r->early, 0, sizeof r->early);
  r->early_n = 0;
  r->probe_n = 0;
}

/* Circular distance between two even-frame starts, in samples. */
static long FrameGap(long a, long b) {
  long d = ((a - b) % kPeriod + kPeriod) % kPeriod;
  return d > kPeriod / 2 ? kPeriod - d : d;
}

/* With probe set, a find is only noted in cand_fstart and cand_fo. */
static int RxAcquire(Mondrian* m, Receiver* r, int frames, float thresh,
                     int probe) {
  /* The long window leaves 240 ms after it for the frequency estimate; the
   * short ones, which only pass on a strong signal, use what they have. */
  int tail = frames == kAcqFrames ? kPeriod : 0;
  int n = frames * kFrame, off = r->len - n - kNfft - tail;
  if (off < 0 || r->base + off < r->fresh) return 0;
  const Cpx* y = r->buf + off;
  float *metric0 = r->metric, *metric1 = r->metric + kPeriod, mean = 0;
  memset(r->metric, 0, sizeof(float) * 2 * kPeriod);
  for (int root = 0; root < 2; root++) {
    float* metric_now = root ? metric1 : metric0;
    const Cpx* p = r->ptime[root];
    for (int i = 0; i < n; i++) {
      float sr = 0, si = 0;
      for (int k = 0; k < kNfft; k++) { /* y * conj(p) */
        sr += y[i + k].re * p[k].re + y[i + k].im * p[k].im;
        si += y[i + k].im * p[k].re - y[i + k].re * p[k].im;
      }
      metric_now[i % kPeriod] += sr * sr + si * si;
    }
    for (int i = 0; i < kPeriod; i++) mean += metric_now[i] / kPeriod;
  }
  /* A frequency offset f moves the two pilots' peaks by +-kKappa*f samples.
   * Multiply the metrics so only the shift that lines up every path wins. */
  int bestd = 0;
  double bests = -1;
  for (int d = -14; d <= 14; d++) {
    double s = 0;
    for (int t = 0; t < kPeriod; t++)
      s += (double)metric0[(t - d + kPeriod) % kPeriod] *
           metric1[(t + kFrame + d) % kPeriod];
    if (s > bests) {
      bests = s;
      bestd = d;
    }
  }
  int d = bestd, pk = 0;
  float peak = 0;
#define MSUM(t)                                 \
  (metric0[((t) - d + 2 * kPeriod) % kPeriod] + \
   metric1[((t) + kFrame + d + kPeriod) % kPeriod])
  for (int t = 0; t < kPeriod; t++)
    if (MSUM(t) > peak) {
      peak = MSUM(t);
      pk = t;
    }
  if (!probe && getenv("MONDRIAN_DEBUG"))
    fprintf(stderr, "acq %d q %.2f d %d pk %d\n", frames,
            peak / (mean + 1e-20f), d, pk);
  if (frames == kAcqFrames)
    for (int i = 0; i < kMondrianSearchPoints;
         i++) { /* for a display: strongest point of each bin */
      float b = 0;
      for (int t = i * (kPeriod / kMondrianSearchPoints);
           t < (i + 1) * (kPeriod / kMondrianSearchPoints); t++)
        if (MSUM(t) > b) b = MSUM(t);
      r->acq[i] = b / (mean + 1e-20f);
    }
  if (frames == kAcqFrames) r->acq_serial++;
  if (peak / (mean + 1e-20f) < thresh) return 0;
  /* Both pilots must be there. With only one in the window (a signal that
   * has just started, or the tail of one) the frequency would be a guess. */
  {
    float a = metric0[(pk - d + 2 * kPeriod) % kPeriod],
          b = metric1[(pk + kFrame + d + kPeriod) % kPeriod];
    if ((a < b ? a : b) < 0.25f * (a + b)) return 0;
  }
  for (int back = 36; back > 0; back--) /* earliest strong path */
    if (MSUM(pk - back + kPeriod) > 0.35f * peak) {
      pk = (pk - back + kPeriod) % kPeriod;
      break;
    }
#undef MSUM
  int t0 =
      (pk - kNcp + kPeriod) % kPeriod; /* even frame start, relative to y */
  double fo = bestd / kKappa;
  /* Fine frequency from the cyclic prefix (+-25 Hz around the coarse value). */
  double ar = 0, ai = 0, w = 2 * M_PI * fo * kNfft / kFs;
  for (int s = t0 % kNsym; s + kNsym + kNfft < n + kNfft + tail; s += kNsym)
    for (int i = kNwin; i < kNcp; i++) {
      Cpx a = y[s + i], b = y[s + i + kNfft];
      ar += b.re * a.re + b.im * a.im;
      ai += b.im * a.re - b.re * a.im;
    }
  double cr = ar * cos(w) + ai * sin(w),
         ci = ai * cos(w) - ar * sin(w); /* remove coarse rotation */
  fo += atan2(ci, cr) / (2 * M_PI * kNfft / kFs);
  r->cand_fstart = r->base + off + t0;
  r->cand_fo = fo;
  if (!probe) {
    RxCommit(r, r->cand_fstart, fo);
    r->verify_left = frames == kAcqFrames ? 0 : kVerifyTries;
    r->verify_at = r->cand_fstart + kAcqFrames * kFrame + kNfft + kPeriod;
  }
  (void)m;
  return 1;
}

/* One OFDM symbol starting (prefix) at absolute sample s -> kNc carriers. */
static void RxSymbol(Mondrian* m, Receiver* r, long s, Cpx* y_spec) {
  Cpx x[kNfft], f_spec[kNfft];
  const Cpx* y = r->buf + (s + kNcp - kAdv - r->base);
  double ph =
      r->nco_ph + 2 * M_PI * r->fo * (double)(s + kNcp - kAdv - r->nco_n) / kFs;
  double dph = 2 * M_PI * r->fo / kFs;
  float cr = (float)cos(ph), ci = (float)-sin(ph), sr = (float)cos(dph),
        si = (float)-sin(dph);
  for (int i = 0; i < kNfft; i++) {
    x[i].re = y[i].re * cr - y[i].im * ci;
    x[i].im = y[i].re * ci + y[i].im * cr;
    float t = cr * sr - ci * si;
    ci = cr * si + ci * sr;
    cr = t;
  }
  FftFwd(&m->f160, x, f_spec);
  const float g = sqrtf((float)kNc) / kNfft;
  for (int k = 0; k < kNc; k++) {
    y_spec[k].re = f_spec[kK0 + k].re * g;
    y_spec[k].im = f_spec[kK0 + k].im * g;
  }
}

/* Pilot symbol -> smoothed channel estimate; updates noise and level. */
static void RxPilot(Mondrian* m, Receiver* r, long s, int root, Cpx* h_est,
                    Cpx* h_ls) {
  Cpx y_spec[kNc], own[kNc];
  if (!h_ls) h_ls = own;
  RxSymbol(m, r, s, y_spec);
  const Cpx* pilots = m->pilot[root];
  float sig = 0, res = 0, tr = 0;
  for (int k = 0; k < kNc; k++) {
    h_ls[k].re = y_spec[k].re * pilots[k].re + y_spec[k].im * pilots[k].im;
    h_ls[k].im = y_spec[k].im * pilots[k].re - y_spec[k].re * pilots[k].im;
    sig += h_ls[k].re * h_ls[k].re + h_ls[k].im * h_ls[k].im;
  }
  const float* w0 = m->bank + (size_t)1 * kNc * kNc * 2;
  for (int j = 0; j < kNc; j++) {
    float hr = 0, hi = 0;
    const float* w = w0 + (size_t)j * kNc * 2;
    for (int k = 0; k < kNc; k++) {
      hr += h_ls[k].re * w[2 * k] - h_ls[k].im * w[2 * k + 1];
      hi += h_ls[k].re * w[2 * k + 1] + h_ls[k].im * w[2 * k];
    }
    res += (h_ls[j].re - hr) * (h_ls[j].re - hr) +
           (h_ls[j].im - hi) * (h_ls[j].im - hi);
    tr += w[2 * j];
  }
  float s2 = res / kNc / (1.0f - tr / kNc);
  sig /= kNc;
  r->pilot = (sig - s2) / (s2 + 1e-20f);
  if (r->s2 <= 0) {
    r->s2 = s2;
    r->sig = sig;
  } else {
    r->s2 += 0.15f * (s2 - r->s2);
    r->sig += 0.15f * (sig - r->sig);
  }
  float snr_db = 10.0f * log10f(fmaxf((r->sig - r->s2) / r->s2, 1e-3f));
  int idx = snr_db < 4 ? 0 : snr_db < 12 ? 1 : snr_db < 21 ? 2 : 3;
  const float* wb = m->bank + (size_t)idx * kNc * kNc * 2;
  for (int j = 0; j < kNc; j++) {
    float hr = 0, hi = 0;
    const float* w = wb + (size_t)j * kNc * 2;
    for (int k = 0; k < kNc; k++) {
      hr += h_ls[k].re * w[2 * k] - h_ls[k].im * w[2 * k + 1];
      hi += h_ls[k].re * w[2 * k + 1] + h_ls[k].im * w[2 * k];
    }
    h_est[j].re = hr;
    h_est[j].im = hi;
  }
}

/* Where is the earliest strong path? Returns its delay in samples relative
 * to the FFT window start (kAdv when timing is right). */
static float RxDelay(Receiver* r, const Cpx* h_est, int parity) {
  float peak = 0;
  for (int t = 0; t < 64; t++) {
    double tau = t - 12, sr = 0, si = 0, wr = 0, wi = 0;
    for (int k = 0; k < kNc; k++) {
      double a = 2 * M_PI * (kK0 + k) * tau / kNfft;
      double xr = h_est[k].re * cos(a) - h_est[k].im * sin(a),
             xi = h_est[k].re * sin(a) + h_est[k].im * cos(a);
      double w = 0.5 - 0.5 * cos(2 * M_PI * (k + 0.5) /
                                 kNc); /* for the display: no sidelobes */
      sr += xr;
      si += xi;
      wr += w * xr;
      wi += w * xi;
    }
    r->prof_now[t] = (float)(wr * wr + wi * wi);
    r->prof[t] += 0.1f * ((float)(sr * sr + si * si) - r->prof[t]);
    r->prof2[parity][t] +=
        0.4f * ((float)(sr * sr + si * si) - r->prof2[parity][t]);
    if (r->prof[t] > peak) peak = r->prof[t];
  }
  for (int t = 0; t < 64; t++)
    if (r->prof[t] > 0.35f * peak) return (float)(t - 12);
  return kAdv;
}

/* A lock can land on a late path when the first one was in a fade at that
 * moment. The smoothed channel estimate leaves out what lies before the
 * window, so this looks at the bare pilot: samples to move back, or 0. */
enum { kEarlyMin = 6 }; /* smaller errors are left to the slow tracking */
static int RxEarly(Receiver* r, const Cpx* h_ls) {
  float peak = 0;
  for (int t = 0; t < 64; t++) {
    double a0 = 2 * M_PI * (t - 40) / kNfft, sr = 0, si = 0, c = cos(a0 * kK0),
           d = sin(a0 * kK0), cs = cos(a0), sn = sin(a0);
    for (int k = 0; k < kNc; k++) {
      double w = 0.5 - 0.5 * cos(2 * M_PI * (k + 0.5) / kNc);
      sr += w * (h_ls[k].re * c - h_ls[k].im * d);
      si += w * (h_ls[k].re * d + h_ls[k].im * c);
      double x = c * cs - d * sn;
      d = c * sn + d * cs;
      c = x;
    }
    r->early[t] += 0.1f * ((float)(sr * sr + si * si) - r->early[t]);
    if (r->early[t] > peak) peak = r->early[t];
  }
  int t = 0;
  while (r->early[t] < 0.35f * peak) t++;
  while (t < 63 && r->early[t + 1] > r->early[t])
    t++; /* the top of that path, not its slope */
  int back = kAdv - (t - 40);
  r->early_n = back >= kEarlyMin ? r->early_n + 1 : 0;
  return r->early_n >= 6 ? back : 0;
}

/* Frequency error left after correction, from the cyclic prefixes of the
 * five symbols of the frame starting at s, as a complex correlation whose
 * angle is 2 pi f / 50 Hz (range +-25 Hz). */
static void RxCpCorr(Receiver* r, long s, double* cr, double* ci) {
  double ar = 0, ai = 0;
  for (int l = 0; l < 5; l++) {
    const Cpx* y = r->buf + (s + (long)l * kNsym - r->base);
    for (int i = 8; i < kNcp; i++) {
      Cpx a = y[i], b = y[i + kNfft];
      ar += b.re * a.re + b.im * a.im;
      ai += b.im * a.re - b.re * a.im;
    }
  }
  double w = 2 * M_PI * r->fo * kNfft / kFs;
  *cr = ar * cos(w) + ai * sin(w);
  *ci = ai * cos(w) - ar * sin(w);
}

/* A transmission normally ends with a marker. If that is lost, the lock is kept
 * for a while, as the signal may only be fading, and the decoder would turn the
 * noise into voice-like sound. So the sound is turned off when the pilots are
 * gone. `now` is one pilot's signal over noise: without a signal it stays under
 * kPilotNone 19 times in 20. A signal that was strong is believed gone at once,
 * others after two pilots, a weak one after three. Returns 1 when it has been
 * gone long enough to give up the lock. */
static const float kPilotNone = 0.3f;
static const float kPilotSure = 0.6f;
static const float kPilotStrong = 30.0f; /* about 14 dB SNR */
static const float kPilotWeak = 4.0f;    /* about 5 dB */
enum { kSilentFrames = 16 };             /* 1.9 s */
static int RxGate(Receiver* r, float now, float* out, int n) {
  if (now < kPilotNone) {
    r->gone++;
    r->silent++;
  } else {
    if (!r->mute || now > kPilotSure) {
      r->gone = 0;
      r->silent = 0;
      r->mute = 0;
    }
    r->usual += 0.15f * (now - r->usual);
  }
  if (r->gone >= (r->usual > kPilotStrong ? 1 : r->usual > kPilotWeak ? 2 : 3))
    r->mute = 1;
  const float to = r->mute ? 0.0f : 1.0f, by = 1.0f / 160; /* over 10 ms */
  for (int i = 0; i < n; i++) {
    r->vol = r->vol < to ? fminf(r->vol + by, to) : fmaxf(r->vol - by, to);
    out[i] *= r->vol;
  }
  return r->silent >= kSilentFrames;
}

/* Process one frame (pilot, 4 data symbols, next pilot). Returns speech
 * samples. */
static int RxFrame(Mondrian* m, Receiver* r, float* out) {
  Cpx h_n[kNc], h_b[kNc], y_spec[kNc];
  int root = r->frame & 1, nout = 0;
  if (!r->have_prev) {
    RxPilot(m, r, r->fstart, root, r->h_prev, 0);
    r->have_prev = 1;
  }
  /* End of transmission: two marker symbols follow the closing pilot. */
  int marks = 0;
  for (int j = 1; j <= 2; j++) {
    float cr = 0, py = 0, ph = 0;
    RxSymbol(m, r, r->fstart + (long)j * kNsym, y_spec);
    for (int k = 0; k < kNc; k++) {
      Cpx e = m->eoo[k], h = r->h_prev[k];
      float er = e.re * h.re - e.im * h.im,
            ei = e.re * h.im + e.im * h.re; /* expected */
      cr += y_spec[k].re * er + y_spec[k].im * ei;
      py += y_spec[k].re * y_spec[k].re + y_spec[k].im * y_spec[k].im;
      ph += er * er + ei * ei;
    }
    marks += cr > 0.45f * sqrtf(py * ph + 1e-20f);
  }
  if (marks == 2) {
    r->sync = 0;
    r->last_search = r->fstart + 3 * kNsym;
    r->fresh = r->fstart + 4 * kNsym;
    r->ended = 1;
    DecReset(m);
    return 0;
  }
  RxPilot(m, r, r->fstart + kFrame, root ^ 1, h_n, h_b);
  const float now = r->pilot;
  float rr = 0, ri = 0;
  for (int k = 0; k < kNc; k++) { /* common rotation between the pilots */
    rr += h_n[k].re * r->h_prev[k].re + h_n[k].im * r->h_prev[k].im;
    ri += h_n[k].im * r->h_prev[k].re - h_n[k].re * r->h_prev[k].im;
  }
  float phi = atan2f(ri, rr), llr[kNslot] = {0}, s2 = fmaxf(r->s2, 1e-6f);
  for (int j = 0; j < kNd; j++) {
    float w = (j + 1) / (float)kNf, sym[2 * kNv], csi[kNv];
    float ca = cosf(phi * w), sa = sinf(phi * w), cb = cosf(phi * (1 - w)),
          sb = -sinf(phi * (1 - w));
    RxSymbol(m, r, r->fstart + (long)(j + 1) * kNsym, y_spec);
    for (int k = 0, i = 0; k < kNc; k++) {
      Cpx a = r->h_prev[k], b = h_n[k], h_est;
      h_est.re =
          (a.re * ca - a.im * sa) * (1 - w) + (b.re * cb - b.im * sb) * w;
      h_est.im =
          (a.re * sa + a.im * ca) * (1 - w) + (b.re * sb + b.im * cb) * w;
      float p = h_est.re * h_est.re + h_est.im * h_est.im;
      float zr = y_spec[k].re * h_est.re + y_spec[k].im * h_est.im,
            zi = y_spec[k].im * h_est.re - y_spec[k].re * h_est.im;
      int slot = -1;
      for (int q = 0; q < kNslot; q++)
        if (SlotCarrier(j, q) == k) slot = q;
      r->scope[(j * kNc + k) * 2] = zr / (p + s2);
      r->scope[(j * kNc + k) * 2 + 1] = zi / (p + s2);
      if (slot >= 0) {
        llr[(slot + j) % kNslot] += zr / s2;
        continue;
      }
      sym[2 * i] = zr / (p + s2);
      sym[2 * i + 1] = zi / (p + s2);
      float snr = p / s2;
      csi[i++] = log10f(snr < 1e-2f ? 1e-2f : snr > 1e4f ? 1e4f : snr);
    }
    nout += MondrianDecodeFrame(m, sym, csi, out + nout);
  }
  const int over = RxGate(r, now, out, nout);
  for (int k = 0; k < kNc; k++)
    r->car_snr[k] =
        10.0f *
        log10f((h_n[k].re * h_n[k].re + h_n[k].im * h_n[k].im) / s2 + 1e-6f);
  for (int b = 0; b < kNslot; b++)
    r->id_acc[(r->id_n + b) % kIdBlock] += llr[b];
  for (int b = 0; b < kNslot; b++)
    r->data_hist[(r->id_n + b) % kMondrianDataHist] = llr[b];
  r->id_n += kNslot;
  if (r->id_n >= kIdBlock && (r->id_n / kNslot) % 10 == 0) IdTry(r);

  /* tracking: frequency from the pilot-to-pilot rotation, timing from the delay
   * profile */
  long next = r->fstart + kFrame;
  r->nco_ph += 2 * M_PI * r->fo * (double)(next - r->nco_n) / kFs;
  r->nco_ph = fmod(r->nco_ph, 2 * M_PI);
  r->nco_n = next;
  float snr_db = 10.0f * log10f(fmaxf((r->sig - r->s2) / r->s2, 1e-3f));
  /* The pilot-to-pilot phase only sees +-4 Hz. The cyclic prefix sees +-25 Hz:
   * use it to catch a retune (someone turning the dial) and jump there. */
  double cr, ci;
  RxCpCorr(r, r->fstart, &cr, &ci);
  r->cp_re = 0.75 * r->cp_re + cr;
  r->cp_im = 0.75 * r->cp_im + ci;
  r->cp_n++;
  double cpf = atan2(r->cp_im, r->cp_re) /
               (2 * M_PI * kNfft / kFs); /* averaged over about 0.5 s */
  double cp1 = atan2(ci, cr) / (2 * M_PI * kNfft / kFs); /* this frame alone */
  /* The pilot phase is precise but only sees +-4 Hz. Beyond that, go by the
   * prefix estimate: jump when the half-second average and the last frames
   * agree that we are off, by what those frames measured. */
  double fphi = phi / (2 * M_PI * kFrame / kFs);
  double rep = kFs / (double)kFrame; /* the pilot phase repeats every 8.33 Hz */
  double agree =
      fabs(remainder(fphi - cp1, rep)); /* does it fit the prefix estimate? */
  int off = fabs(cpf) > 3.5 && fabs(cp1) > 3.5 && cp1 * cpf > 0 &&
            (r->far == 0 || fabs(cp1 - r->cp_last) < 4.0) &&
            (fabs(cpf) > 8.0 || agree < 2.0);
  r->far = off ? r->far + 1 : 0;
  if (kRetuneOn && r->cp_n >= 3 && r->far >= (fabs(cpf) > 8.0 ? 2 : 3)) {
    r->fo += 0.5 * (cp1 + r->cp_last);
    r->cp_re = r->cp_im = 0;
    r->cp_n = 0;
    r->bad = 0;
    r->far = 0;
    memset(r->prof2, 0,
           sizeof r->prof2); /* so a whole-carrier error shows up fast */
  } else if (snr_db > -3.0f)
    r->fo += 0.15 * fphi;
  r->cp_last = cp1;
  float dly = RxDelay(r, h_n, (r->frame + 1) & 1);
  r->slip_votes += dly > kAdv + 2.5f ? 1
                   : dly < kAdv - 2.5f
                       ? -1
                       : -(r->slip_votes > 0) + (r->slip_votes < 0);
  memcpy(r->h_prev, h_n, sizeof h_n);
  r->fstart = next;
  r->frame++;
  if (r->slip_votes >= 8 || r->slip_votes <= -8) {
    int step = r->slip_votes > 0 ? 1 : -1;
    r->fstart += step; /* move the window */
    memmove(r->prof + (step > 0 ? 0 : 1), r->prof + (step > 0 ? 1 : 0),
            sizeof(float) * 63);
    r->slip_votes = 0;
    RxPilot(m, r, r->fstart, r->frame & 1, r->h_prev,
            0); /* same pilot, new timing */
  }
  int back = RxEarly(r, h_b);
  if (back && r->fstart - back + kNcp - kAdv >=
                  r->base) { /* locked on a late path: go to the first one */
    r->fstart -= back;
    memset(r->prof, 0, sizeof r->prof);
    memset(r->prof2, 0, sizeof r->prof2);
    memset(r->early, 0, sizeof r->early);
    r->early_n = 0;
    r->slip_votes = 0;
    r->s2 = 0; /* the noise was measured with the wrong timing */
    RxPilot(m, r, r->fstart, r->frame & 1, r->h_prev, 0);
  }
  /* Off by a whole carrier or more (a big retune): the two pilot chirps then
   * see the channel at different delays, kKappa samples per Hz apart. Compare
   * their delay profiles; if they disagree steadily, move by that many
   * carriers. */
  {
    float best = 0;
    int lag = 0;
    for (int shift = -15; shift <= 15; shift++) {
      float c = 0;
      for (int t = 15; t < 49; t++)
        c += r->prof2[0][t] * r->prof2[1][t + shift];
      if (c > best) {
        best = c;
        lag = shift;
      }
    }
    int n = (int)lround(lag / (2.0 * kKappa * kDfHz));
    r->bad = n != 0 && n == r->bad_n ? r->bad + 1 : 0;
    r->bad_n = n;
    if (kRetuneOn && r->bad >= 3) {
      r->fo += kRetuneSign * n * kDfHz;
      r->bad = 0;
      r->cp_re = r->cp_im = 0;
      r->cp_n = 0;
      memset(r->prof2, 0, sizeof r->prof2);
    }
  }
  r->lost = snr_db < -7.0f ? r->lost + 1 : 0;
  if (r->lost > kLostFrames || over) {
    r->sync = 0;
    r->last_search = r->base + r->len;
    r->fresh = r->fstart;
    DecReset(m);
  }
  return nout;
}

int MondrianRx(Mondrian* m, const float* modem, int n, float* out) {
  Receiver* r = m->rx;
  int nout = 0;
  while (n > 0) {
    int chunk = n > kFrame ? kFrame : n;
    if (r->len + chunk > kRxCap) { /* drop the oldest part */
      long keep_from = r->sync ? r->fstart - (kAcqFrames + 3) * kFrame
                               : r->base + r->len - (kAcqFrames + 3) * kFrame;
      int drop = (int)(keep_from - r->base);
      if (drop > r->len) drop = r->len;
      if (drop < chunk) drop = chunk; /* cannot happen with these sizes */
      memmove(r->buf, r->buf + drop, sizeof(Cpx) * (size_t)(r->len - drop));
      r->len -= drop;
      r->base += drop;
    }
    for (int i = 0; i < chunk; i++) {
      memmove(r->hist, r->hist + 1, sizeof(float) * (kRxTaps - 1));
      r->hist[kRxTaps - 1] = modem[i];
      float sr = 0, si = 0;
      for (int k = 0; k < kRxTaps;
           k++) { /* convolution: newest sample meets tap 0 */
        sr += r->fir[kRxTaps - 1 - k].re * r->hist[k];
        si += r->fir[kRxTaps - 1 - k].im * r->hist[k];
      }
      r->buf[r->len].re = sr;
      r->buf[r->len].im = si;
      r->len++;
    }
    modem += chunk;
    n -= chunk;
    if (!r->sync && r->base + r->len - r->last_search >= kAcqStep) {
      r->last_search = r->base + r->len;
      int full = ++r->searches % (kPeriod / kAcqStep) ==
                 0; /* the long window every 240 ms, as before */
      if (RxAcquire(m, r, 2, kAcqT2, 0) || RxAcquire(m, r, 4, kAcqT4, 0) ||
          (full && RxAcquire(m, r, kAcqFrames, kMondrianSearchThreshold, 0))) {
        r->sync = 1;
        DecReset(m);
      }
      r->last_probe = r->base + r->len;
    }
    if (r->sync && r->base + r->len - r->last_probe >= kAcqStep) {
      r->last_probe = r->base + r->len;
      long mine = r->fstart - (r->frame & 1) * kFrame;
      /* A smaller timing difference counts too, when what we are tracking has
       * gone bad. */
      if (RxAcquire(m, r, 2, kAcqT2, 1) &&
          (FrameGap(r->cand_fstart, mine) > kJumpTol ||
           (FrameGap(r->cand_fstart, mine) > 8 && r->lost >= 2))) {
        if (r->probe_n && FrameGap(r->cand_fstart, r->prev_cand) <= 8) {
          if (getenv("MONDRIAN_DEBUG"))
            fprintf(stderr, "jump %ld samples\n",
                    FrameGap(r->cand_fstart, mine));
          RxCommit(r, r->cand_fstart, r->cand_fo);
          r->verify_left = kVerifyTries;
          r->verify_at = r->cand_fstart + kAcqFrames * kFrame + kNfft + kPeriod;
          DecReset(m);
        } else {
          r->prev_cand = r->cand_fstart;
          r->probe_n = 1;
        }
      } else
        r->probe_n = 0;
      if (r->sync && r->verify_left && r->base + r->len >= r->verify_at) {
        r->verify_left--;
        r->verify_at += kPeriod;
        if (RxAcquire(m, r, kAcqFrames, kMondrianSearchThreshold, 1) &&
            FrameGap(r->cand_fstart, mine) <= kJumpTol) {
          r->verify_left = 0;
          if (fabs(r->cand_fo - r->fo) > 25.0) {
            /* same signal, other frequency: restart on it at the frame now due
             */
            long k = (r->fstart - r->cand_fstart + kPeriod / 2) / kPeriod;
            if (getenv("MONDRIAN_DEBUG"))
              fprintf(stderr, "retune %.1f -> %.1f Hz\n", r->fo, r->cand_fo);
            RxCommit(r, r->cand_fstart + k * kPeriod, r->cand_fo);
            DecReset(m);
          } else if (fabs(r->cand_fo - r->fo) > 2.0) {
            /* a few Hz out: the long window measured it over more signal, take
             * its value */
            r->fo = r->cand_fo;
            r->cp_re = r->cp_im = 0;
            r->cp_n = 0;
            r->far = 0;
          }
        }
      }
    }
    while (r->sync &&
           r->fstart + kFrame + kNsym + kNfft + 8 <= r->base + r->len) {
      if (r->fstart + kNcp - kAdv < r->base) {
        r->fstart += kPeriod;
        continue;
      }
      nout += RxFrame(m, r, out + nout);
    }
  }
  return nout;
}
