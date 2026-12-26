/* A minimal AAC-LC encoder with 960-sample frames, only for test tones: long blocks, one codebook, one scale factor. */
#include <math.h>
#include <string.h>
#include <stdint.h>
#include <stdlib.h>
#ifndef H11_READY
#include "common.h"
#include "structs.h"
#include "bits.h"
#include "huffman.h"
#endif
typedef struct { int code, len; } hcode;
#ifdef H11_READY
#include "h11.h"   /* the same table, written by dabair --table: then FAAD2 is not needed */
#else
static hcode H11[17][17];
#endif
typedef struct { uint8_t *p; int n, cap, over; } bw;
static void pb(bw *b, unsigned v, int n) { while (n--) { if (b->n >= b->cap) { b->over = 1; return; } if (v >> n & 1) b->p[b->n / 8] |= (uint8_t)(0x80 >> b->n % 8); b->n++; } }
#ifdef H11_READY
static void enc_init(void) { }
#else
static void enc_init(void) { int c; for (c = 0; c < 4096; c++) { uint8_t b[16] = { (uint8_t)(c >> 4), (uint8_t)(c << 4) }; bitfile l; int16_t s[4] = { 0 }; int n, x, y; memset(&l, 0, sizeof l); faad_initbits(&l, b, sizeof b); if (huffman_spectral_data(11, &l, s)) continue;
    n = (int)faad_get_processed_bits(&l); x = abs(s[0]); y = abs(s[1]); if (x > 16 || y > 16) continue; n -= (x > 0) + (y > 0) + 5 * (x == 16) + 5 * (y == 16); if (n < 4 || n > 12) continue; H11[x][y].len = n; H11[x][y].code = c >> (12 - n); } }
#endif
static void esc(bw *b, int v) { int k = 4; if (v < 16) return; while (v >> (k + 1)) k++; for (int i = 4; i < k; i++) pb(b, 1, 1); pb(b, 0, 1); pb(b, (unsigned)(v - (1 << k)), k); }
static void enc_ics(bw *b, const double *x, int sfb, int lines, double fine) {   /* x: 1920 samples, 16-bit scale */
  static double w[1920]; static float C[300][1920]; static int have; double X[300], top = 1; int k, n, q[300], g; if (!have) { have = 1; for (n = 0; n < 1920; n++) w[n] = sin(M_PI / 1920 * (n + .5)); for (k = 0; k < 300; k++) for (n = 0; n < 1920; n++) C[k][n] = (float)(w[n] * cos(2 * M_PI / 1920 * (n + 480.5) * (k + .5))); }
  for (k = 0; k < lines; k++) { double s = 0; for (n = 0; n < 1920; n++) s += x[n] * C[k][n]; X[k] = 2 * s; if (fabs(X[k]) > top) top = fabs(X[k]); }
  g = 100 + (int)ceil(16. / 3 * log2(pow(top, .75) / fine)); if (g < 0) g = 0; for (k = 0; k < lines; k++) { q[k] = (int)(pow(fabs(X[k]), .75) * pow(2, -3. / 16 * (g - 100)) + .4054); if (X[k] < 0) q[k] = -q[k]; }
  pb(b, (unsigned)g, 8); pb(b, 0, 1); pb(b, 0, 2); pb(b, 0, 1); pb(b, (unsigned)sfb, 6); pb(b, 0, 1); pb(b, 11, 4); pb(b, (unsigned)sfb, 5); pb(b, 0, sfb); pb(b, 0, 3);
  for (k = 0; k < lines; k += 2) { int u = abs(q[k]), v = abs(q[k + 1]); hcode h = H11[u > 16 ? 16 : u][v > 16 ? 16 : v]; if (!h.len) abort(); pb(b, (unsigned)h.code, h.len); if (u) pb(b, q[k] < 0, 1); if (v) pb(b, q[k + 1] < 0, 1); esc(b, u); esc(b, v); }
}
typedef double (*enc_src)(void *, int ch, long n, int rate);
static void enc_any(uint8_t *out, int cap, int core, long frame, enc_src src, void *arg) {   /* two channels; coarser until it fits */
  static double x[2][1920]; int c, n, sfb = core == 48000 ? 20 : core == 24000 ? 26 : 24, lines = core == 48000 ? 132 : core == 24000 ? 188 : 260; double fine;
  for (c = 0; c < 2; c++) for (n = 0; n < 1920; n++) x[c][n] = src(arg, c, frame * 960 + n, core);
  for (fine = 4000; fine > 1; fine /= 1.6) { bw b = { out, 0, cap * 8, 0 }; memset(out, 0, (size_t)cap); pb(&b, 1, 3); pb(&b, 0, 4); pb(&b, 0, 1); for (c = 0; c < 2; c++) enc_ics(&b, x[c], sfb, lines, fine); pb(&b, 7, 3); if (!b.over) return; } abort();
}
typedef struct { const double *hz; double amp; } enc_tone; static double enc_sine(void *a, int c, long n, int rate) { enc_tone *t = a; return t->amp * sin(2 * M_PI * t->hz[c] * (double)n / rate); }
static void enc_au(uint8_t *out, int cap, int core, long frame, const double *hz, double amp) { enc_tone t = { hz, amp }; enc_any(out, cap, core, frame, enc_sine, &t); }
