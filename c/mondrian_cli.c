/* Mondrian command line tool.
 *   mondrian tx WEIGHTS speech16k.wav modem8k.wav [CALLSIGN [GRID]]
 *   mondrian rx WEIGHTS modem8k.wav speech16k.wav
 * WAV files: 16-bit PCM mono. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mondrian.h"

static float* ReadWav(const char* path, int rate, long* n) {
  FILE* f = fopen(path, "rb");
  if (!f) {
    fprintf(stderr, "cannot open %s\n", path);
    exit(1);
  }
  uint8_t h[12], c[8];
  uint32_t sr = 0, len = 0;
  uint16_t ch = 0, bits = 0;
  if (fread(h, 1, 12, f) != 12 || memcmp(h, "RIFF", 4) ||
      memcmp(h + 8, "WAVE", 4)) {
    fprintf(stderr, "%s: not a WAV file\n", path);
    exit(1);
  }
  while (fread(c, 1, 8, f) == 8) {
    uint32_t sz = c[4] | c[5] << 8 | c[6] << 16 | (uint32_t)c[7] << 24;
    if (!memcmp(c, "fmt ", 4)) {
      uint8_t b[16];
      if (fread(b, 1, 16, f) != 16) break;
      ch = (uint16_t)(b[2] | b[3] << 8);
      sr = b[4] | b[5] << 8 | b[6] << 16 | (uint32_t)b[7] << 24;
      bits = (uint16_t)(b[14] | b[15] << 8);
      fseek(f, (long)sz - 16, SEEK_CUR);
    } else if (!memcmp(c, "data", 4)) {
      len = sz;
      break;
    } else
      fseek(f, (long)(sz + (sz & 1)), SEEK_CUR);
  }
  if (ch != 1 || bits != 16 || (int)sr != rate) {
    fprintf(stderr, "%s: need %d Hz 16-bit mono (got %u Hz, %u bit, %u ch)\n",
            path, rate, sr, bits, ch);
    exit(1);
  }
  *n = len / 2;
  int16_t* s = malloc(len);
  *n = (long)fread(s, 2, (size_t)*n, f);
  fclose(f);
  float* x = malloc(sizeof(float) * (size_t)(*n + 1));
  for (long i = 0; i < *n; i++) x[i] = s[i] / 32768.0f;
  free(s);
  return x;
}

static void WriteWav(const char* path, const float* x, long n, int rate) {
  FILE* f = fopen(path, "wb");
  if (!f) {
    fprintf(stderr, "cannot write %s\n", path);
    exit(1);
  }
  uint32_t len = (uint32_t)n * 2, v;
  uint8_t h[44] = "RIFF....WAVEfmt ";
  v = 36 + len;
  memcpy(h + 4, &v, 4);
  v = 16;
  memcpy(h + 16, &v, 4);
  h[20] = 1;
  h[22] = 1;
  v = (uint32_t)rate;
  memcpy(h + 24, &v, 4);
  v = (uint32_t)rate * 2;
  memcpy(h + 28, &v, 4);
  h[32] = 2;
  h[34] = 16;
  memcpy(h + 36, "data", 4);
  memcpy(h + 40, &len, 4);
  fwrite(h, 1, 44, f);
  for (long i = 0; i < n; i++) {
    float s = x[i] * 32767.0f;
    int16_t q = (int16_t)(s > 32767 ? 32767 : s < -32768 ? -32768 : s);
    fwrite(&q, 2, 1, f);
  }
  fclose(f);
}

int main(int argc, char** argv) {
  if (argc < 5 || (strcmp(argv[1], "tx") && strcmp(argv[1], "rx"))) {
    fprintf(stderr,
            "usage: mondrian tx WEIGHTS speech16k.wav modem8k.wav [CALLSIGN "
            "[GRID]]\n"
            "       mondrian rx WEIGHTS modem8k.wav speech16k.wav\n");
    return 1;
  }
  Mondrian* m = MondrianOpen(argv[2]);
  if (!m) {
    fprintf(stderr, "cannot load weights %s\n", argv[2]);
    return 1;
  }
  long n, no = 0;
  if (!strcmp(argv[1], "tx")) {
    float* x = ReadWav(argv[3], kMondrianSpeechRate, &n);
    float* y = malloc(sizeof(float) * (size_t)(n / 2 + 8192));
    if (argc > 5 && MondrianTxSetId(m, argv[5], argc > 6 ? argv[6] : "")) {
      fprintf(stderr, "cannot encode callsign %s\n", argv[5]);
      return 1;
    }
    no = MondrianTx(m, x, (int)n, y);
    no += MondrianTxEnd(m, y + no);
    WriteWav(argv[4], y, no, kMondrianModemRate);
  } else {
    float* x = ReadWav(argv[3], kMondrianModemRate, &n);
    float* y = malloc(sizeof(float) * (size_t)(2 * n + 16384));
    MondrianStatus st;
    int was = 0, nsnr = 0;
    double snr = 0;
    for (long i = 0; i < n; i += 960) {
      no += MondrianRx(m, x + i, (int)(n - i < 960 ? n - i : 960), y + no);
      MondrianRxStatus(m, &st);
      if (st.sync) {
        snr += st.snr_db;
        nsnr++;
      }
      if (st.sync != was) {
        fprintf(stderr, "%7.2f s  %s  offset %+.1f Hz\n", i / 8000.0,
                st.sync ? "locked" : "lost", st.freq_offset);
        was = st.sync;
      }
    }
    MondrianRxStatus(m, &st);
    fprintf(
        stderr,
        "mean SNR while locked %.1f dB, last offset %+.1f Hz, station %s %s\n",
        nsnr ? snr / nsnr : -99.0, st.freq_offset,
        st.callsign[0] ? st.callsign : "(none)", st.grid);
    WriteWav(argv[4], y, no, kMondrianSpeechRate);
  }
  MondrianClose(m);
  return 0;
}
