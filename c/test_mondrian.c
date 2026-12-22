/* Checks the C library against reference vectors from the Python original.
 * usage: test_mondrian WEIGHTS.bin TESTVEC_DIR */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "mondrian.h"

static float* Load(const char* dir, const char* name, long* n) {
  char p[1024];
  snprintf(p, sizeof p, "%s/%s", dir, name);
  FILE* f = fopen(p, "rb");
  if (!f) {
    fprintf(stderr, "missing %s\n", p);
    exit(1);
  }
  fseek(f, 0, SEEK_END);
  *n = ftell(f) / 4;
  fseek(f, 0, SEEK_SET);
  float* x = malloc((size_t)*n * 4);
  if (fread(x, 4, (size_t)*n, f) != (size_t)*n) exit(1);
  fclose(f);
  return x;
}

static double SnrDb(const float* ref, const float* x, long n) {
  double s = 0, e = 0;
  for (long i = 0; i < n; i++) {
    s += (double)ref[i] * ref[i];
    e += (double)(ref[i] - x[i]) * (ref[i] - x[i]);
  }
  return 10 * log10(s / (e + 1e-30));
}

static int Up(const void* a, const void* b) {
  double d = *(const double*)a - *(const double*)b;
  return (d > 0) - (d < 0);
}

int main(int argc, char** argv) {
  if (argc < 3) return 1;
  Mondrian* m = MondrianOpen(argv[1]);
  if (!m) {
    fprintf(stderr, "cannot open weights\n");
    return 1;
  }
  long ns, nv, nz, nc, ny, nt;
  float *speech = Load(argv[2], "speech.f32", &ns),
        *venc = Load(argv[2], "enc_out.f32", &nv);
  float *z = Load(argv[2], "dec_z.f32", &nz),
        *csi = Load(argv[2], "dec_csi.f32", &nc);
  float *yref = Load(argv[2], "dec_out.f32", &ny),
        *txref = Load(argv[2], "tx_audio.f32", &nt);
  long num_frames = ns / 480;
  int fail = 0;

  float* v = malloc((size_t)nv * 4);
  clock_t t0 = clock();
  for (long t = 0; t < num_frames; t++)
    MondrianEncodeFrame(m, speech + t * 480, v + t * 88);
  double te = (double)(clock() - t0) / CLOCKS_PER_SEC;
  double s = SnrDb(venc, v, nv);
  printf("encoder   match %6.1f dB   %.1fx real time\n", s,
         num_frames * 0.03 / te);
  fail |= s < 60;

  float* y = calloc((size_t)ny + 4096, 4);
  long n = 0;
  t0 = clock();
  MondrianDecoderNoise(m, 0);
  for (long t = 0; t < num_frames; t++)
    n += MondrianDecodeFrame(m, z + t * 88, csi + t * 44, y + n);
  double td = (double)(clock() - t0) / CLOCKS_PER_SEC;
  s = SnrDb(yref, y, n);
  /* Also in pieces of 0.1 s. The harmonic source stops at 7600 Hz, so when a
   * harmonic crosses that edge, rounding can switch it off one sample earlier
   * or later than in the reference. That is far below hearing but costs one
   * or two pieces up to 40 dB of match; an actual fault shows in most of them.
   */
  double seg[4096];
  int ns10 = 0;
  for (long i = 0; i + 1600 <= n && ns10 < 4096; i += 1600)
    seg[ns10++] = SnrDb(yref + i, y + i, 1600);
  qsort(seg, (size_t)ns10, sizeof *seg, Up);
  double med = ns10 ? seg[ns10 / 2] : 0, low = ns10 ? seg[0] : 0;
  printf(
      "decoder   match %6.1f dB   %.1fx real time   (0.1 s pieces: median "
      "%.1f, worst %.1f dB)\n",
      s, num_frames * 0.03 / td, med, low);
  fail |= s < 40 || med < 60 || low < 30;

  float* tx = calloc((size_t)nt + 8192, 4);
  MondrianTxReset(m);
  n = MondrianTx(m, speech, (int)ns, tx);
  n += MondrianTxEnd(m, tx + n);
  for (long i = 0; i < n; i++) tx[i] *= 2.0f; /* undo kTxGain */
  /* the library also sends the end marker (2 symbols); compare up to where the
   * reference tails off */
  s = n == nt + 384 ? SnrDb(txref, tx, nt - 160) : 0;
  printf("transmit  match %6.1f dB   (%ld samples, reference %ld)\n", s, n, nt);
  fail |= s < 50;
  MondrianClose(m);
  printf(fail ? "FAIL\n" : "PASS\n");
  return fail;
}
