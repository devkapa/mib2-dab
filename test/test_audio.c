/* Tones through the whole chain: encoder, transmitter, radio channel, receiver, sound. The tones have to come out clean, at the right level and side. */
#include "tx.h"
#include "../src/dabaudio.h"
#include "enc960.h"
#include <stdio.h>
static tx_t T; static dab_t D; static dab_audio A; static uint8_t iq[(DAB_FRAME + 4096) * 2]; static long at[TXN]; static int16_t pcm[48000 * 2 * 12]; static int np; static const double HZ[2] = { 1000, 1730 };
static void fill(void *a, int k, uint8_t *b, int n) { (void)a; enc_au(b, n, T.st[k].dac48 ? T.st[k].sbr ? 24000 : 48000 : T.st[k].sbr ? 16000 : 32000, at[k]++, HZ, 12000); }
static void take(void *a, const int16_t *p, int n, int rate) { (void)a; (void)rate; if (np + n <= 48000 * 12) { memcpy(pcm + 2 * np, p, (size_t)n * 4); np += n; } }
static double tone(int ch, double hz, int rate, double *snr) { int i, from = np / 2, n = rate; double s = 0, c = 0, e = 0, r = 0; for (i = 0; i < n; i++) { double v = pcm[2 * (from + i) + ch], w = 2 * M_PI * hz * i / rate; s += v * sin(w); c += v * cos(w); } s *= 2. / n; c *= 2. / n; for (i = 0; i < n; i++) { double v = pcm[2 * (from + i) + ch], w = 2 * M_PI * hz * i / rate, m = s * sin(w) + c * cos(w); e += m * m; r += (v - m) * (v - m); } *snr = 10 * log10(e / (r + 1e-9)); return sqrt(s * s + c * c); }
int main(int argc, char **argv) {
  static const tx_stn S[TXN] = { { 0x1201, "SBR 48", { 1, 0, 3, 0, 0, 48, 64 }, 1, 1 }, { 0x1202, "LC 48", { 1, 0, 2, 0, 60, 96, 96 }, 1, 0 }, { 0x1203, "SBR 32", { 1, 0, 3, 1, 700, 72, 128 }, 0, 1 } };
  int k = argc > 1 ? atoi(argv[1]) : 0, i, sel = -1, rate, bad = 0; tx_chan ch = { 12, 700, 20, .3, 120, 30 }; double a, s; enc_init(); tx_init(&T, S, &ch, 77); T.fill = fill; dab_init(&D); A.pcm = take; D.on_au = dab_audio_frame; D.arg = &A;
  for (i = 0; i < 50; i++) { dab_feed(&D, iq, tx_iq(&T, iq, DAB_FRAME + 4096)); if (sel) sel = dab_select(&D, S[k].sid); }
  rate = A.rate; for (i = 0; i < 2; i++) { a = np > rate * 5 / 2 ? tone(i, HZ[i], rate, &s) : (s = 0); int ok = a > 11000 && a < 13000 && s > 35; printf("%s %s, %s: level %.0f of 12000, %.0f dB clean, %d Hz, %u frames, %u bad\n", ok ? "ok    " : "FAILED", S[k].name, i ? "right" : "left", a, s, rate, A.good, A.bad); bad += !ok; }
  if (argc > 2) { FILE *f = fopen(argv[2], "wb"); fwrite(pcm, 4, (size_t)np, f); fclose(f); } dab_audio_close(&A); return bad || A.bad;
}
