/* A test transmitter: one made-up DAB ensemble as 8-bit I/Q, with a channel (noise, frequency offset, clock error, echo). Only for tests: nothing is radiated. */
#include "../src/dab.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
typedef struct { uint32_t sid; const char *name; dab_sub s; int dac48, sbr; } tx_stn;
typedef struct { double snr_db, hz, ppm, echo; int echo_at; double gain; } tx_chan;
enum { TXN = 3 };
typedef struct { uint32_t len, sum; } tx_au;
typedef struct {
  tx_stn st[TXN]; tx_chan ch; cf w[DAB_N], ref[DAB_N], tmp[DAB_N]; int16_t car[DAB_K]; uint8_t e[512], l[256];
  uint8_t sf[TXN][DAB_MAXKBPS * 15], hist[TXN][16][DAB_CIFBITS]; int cif; tx_au au[TXN][4096]; int nau[TXN]; uint64_t rnd; cf fr[DAB_FRAME]; cf tail[4096]; double pos, ph; long made; void (*fill)(void *, int, uint8_t *, int); void *arg; int eid, ecc; const char *ename;
} tx_t;
static uint32_t rnd(tx_t *t) { t->rnd ^= t->rnd << 13; t->rnd ^= t->rnd >> 7; t->rnd ^= t->rnd << 17; return (uint32_t)(t->rnd >> 16); }
static double gauss(tx_t *t) { return sqrt(-2 * log((rnd(t) + 1.0) / 4294967297.0)) * cos(6.283185307 * rnd(t) / 4294967296.0); }
static uint32_t sum32(const uint8_t *p, int n) { uint32_t h = 2166136261u; while (n--) h = (h ^ *p++) * 16777619u; return h; }
static uint8_t gm(tx_t *t, uint8_t a, uint8_t b) { return a && b ? t->e[t->l[a] + t->l[b]] : 0; }
static void put12(uint8_t *f, int b, int v) { int i; for (i = 0; i < 12; i++) if (v >> (11 - i) & 1) f[(b + i) / 8] |= (uint8_t)(0x80 >> (b + i) % 8); }
static void tx_super(tx_t *t, int k) {
  tx_stn *q = t->st + k; uint8_t *f = t->sf[k], g[11] = { 1 }; int s = q->s.kbps / 8, total = 110 * s, na = q->dac48 ? q->sbr ? 3 : 6 : q->sbr ? 2 : 4, first = q->dac48 ? q->sbr ? 6 : 11 : q->sbr ? 5 : 8, at[7], i, j;
  memset(f, 0, (size_t)(120 * s)); at[0] = first; at[na] = total; for (i = 1; i < na; i++) at[i] = first + (total - first) * i / na + (int)(rnd(t) % 9) - 4;
  f[2] = (uint8_t)(q->dac48 << 6 | q->sbr << 5 | 1 << 4); for (i = 1; i < na; i++) put12(f, 24 + (i - 1) * 12, at[i]);
  for (i = 0; i < na; i++) { int n = at[i + 1] - at[i] - 2; uint16_t c; if (t->fill) t->fill(t->arg, k, f + at[i], n); else for (j = 0; j < n; j++) f[at[i] + j] = (uint8_t)rnd(t); c = dab_crc(f + at[i], n); f[at[i] + n] = (uint8_t)(c >> 8); f[at[i] + n + 1] = (uint8_t)c; if (t->nau[k] < 4096) { t->au[k][t->nau[k]].len = (uint32_t)n; t->au[k][t->nau[k]++].sum = sum32(f + at[i], n); } }
  { uint16_t c = dab_fire(f + 2); f[0] = (uint8_t)(c >> 8); f[1] = (uint8_t)c; }
  for (i = 0; i < 10; i++) for (j = i + 1; j > 0; j--) g[j] ^= gm(t, g[j - 1], t->e[i]);   /* product of (x - a^i), highest power first */
  for (i = 0; i < s; i++) { uint8_t r[11] = { 0 }; for (j = 0; j < 110; j++) { uint8_t fb = f[i + j * s] ^ r[0]; int m; for (m = 0; m < 10; m++) r[m] = r[m + 1] ^ gm(t, fb, g[m + 1]); } for (j = 0; j < 10; j++) f[i + (110 + j) * s] = r[j]; }
}
static int tx_code(const uint8_t *in, int nbits, const int l[2], const int pi[2], uint8_t *out) {   /* dispersal, convolution, puncturing */
  static const unsigned G[4] = { 0x6d, 0x4f, 0x53, 0x6d }; unsigned r = 511, sr = 0; int i, j, n = 0;
  for (i = 0; i < nbits + 6; i++) { unsigned b = 0; if (i < nbits) { unsigned p = (r >> 8 ^ r >> 4) & 1; r = (r << 1 | p) & 511; b = (in[i / 8] >> (7 - i % 8) & 1u) ^ p; } sr = (sr << 1 | b) & 127;
    for (j = 0; j < 4; j++) { int at = (i * 4 + j) % 32, keep = i >= nbits ? j < 2 : dab_punct(i / 32 < l[0] ? pi[0] : pi[1], at); if (keep) out[n++] = (uint8_t)(__builtin_popcount(sr & G[j]) & 1); } }
  return n;
}
static void fig_label(uint8_t *f, int *n, int ext, uint32_t id, const char *s) { int i, k = *n; f[k++] = 1 << 5 | 21; f[k++] = (uint8_t)ext; f[k++] = (uint8_t)(id >> 8); f[k++] = (uint8_t)id; for (i = 0; i < 16; i++) f[k++] = (uint8_t)(i < (int)strlen(s) ? s[i] : ' '); f[k++] = 0xff; f[k++] = 0; *n = k; }
static void tx_fib(tx_t *t, int no, uint8_t *f) {
  int n = 0, i; uint16_t c; memset(f, 0, 32);
  if (no == 0) { f[n++] = 5; f[n++] = 0; f[n++] = (uint8_t)(t->eid >> 8); f[n++] = (uint8_t)t->eid; f[n++] = (uint8_t)(t->cif / 250 % 20); f[n++] = (uint8_t)(t->cif % 250);
    f[n++] = 1 + 4 * TXN; f[n++] = 1; for (i = 0; i < TXN; i++) { dab_sub *s = &t->st[i].s; f[n++] = (uint8_t)((i + 3) << 2 | s->start >> 8); f[n++] = (uint8_t)s->start; f[n++] = (uint8_t)(0x80 | s->optb << 4 | (s->level - 1) << 2 | s->size >> 8); f[n++] = (uint8_t)s->size; } if (t->ecc) { f[n++] = 4; f[n++] = 9; f[n++] = 0; f[n++] = (uint8_t)t->ecc; f[n++] = 1; } }
  else if (no == 1) { f[n++] = 1 + 5 * TXN; f[n++] = 2; for (i = 0; i < TXN; i++) { f[n++] = (uint8_t)(t->st[i].sid >> 8); f[n++] = (uint8_t)t->st[i].sid; f[n++] = 1; f[n++] = 63; f[n++] = (uint8_t)((i + 3) << 2 | 2); } }
  else { i = t->cif % (TXN + 1); if (i == TXN) fig_label(f, &n, 0, (uint32_t)t->eid, t->ename); else fig_label(f, &n, 1, t->st[i].sid, t->st[i].name); }
  if (n < 30) f[n] = 0xff; c = dab_crc(f, 30); f[30] = (uint8_t)(c >> 8); f[31] = (uint8_t)c;
}
static void tx_init(tx_t *t, const tx_stn *st, const tx_chan *ch, uint64_t seed) { memset(t, 0, sizeof *t); memcpy(t->st, st, sizeof t->st); t->ch = *ch; t->rnd = seed; t->eid = 0x1001; t->ename = "Test ensemble"; dab_tables(t->w, t->ref, t->car); dab_gf(t->e, t->l); }
static void tx_frame(tx_t *t) {   /* 96 ms into fr[] */
  static uint8_t bits[DAB_SYMS][DAB_K * 2]; uint8_t *flat = &bits[0][0]; int c, i, j, l; static const int fl[2] = { 21, 3 }, fp[2] = { 16, 15 }; cf *o = t->fr; static cf cur[DAB_N], x[DAB_N];
  for (l = 0; l < DAB_SYMS; l++) for (i = 0; i < DAB_K * 2; i++) bits[l][i] = rnd(t) & 1;
  for (c = 0; c < 4; c++, t->cif++) {
    uint8_t f[96]; for (i = 0; i < 3; i++) tx_fib(t, i, f + 32 * i); if (tx_code(f, 768, fl, fp, flat + DAB_K * 2 + c * 2304) != 2304) abort();
    for (i = 0; i < TXN; i++) { static uint8_t b[DAB_CIFBITS]; dab_sub *s = &t->st[i].s; int pl[2], pp[2], nb = dab_plan(s, pl, pp), n = s->size * 64; if (t->cif % 5 == 0) tx_super(t, i);
      if (nb < 0 || (pl[0] + pl[1]) * 32 != nb || tx_code(t->sf[i] + t->cif % 5 * (nb / 8), nb, pl, pp, b) != n) abort();   /* the sizes of the standard's tables have to fit */
      memcpy(t->hist[i][t->cif & 15], b, (size_t)n); for (j = 0; j < n; j++) { int k = s->start * 64 + j; bits[4 + c * 18 + k / 3072][k % 3072] = t->hist[i][(t->cif - dab_delay[j & 15]) & 15][j]; } }
  }
  memset(o, 0, sizeof(cf) * DAB_TNULL); o += DAB_TNULL; memcpy(cur, t->ref, sizeof cur);
  for (l = 0; l < DAB_SYMS; l++, o += DAB_TS) {
    if (l) for (i = 0; i < DAB_K; i++) { cf *z = cur + t->car[i], a; float re = bits[l][i] ? -.70710678f : .70710678f, im = bits[l][i + DAB_K] ? -.70710678f : .70710678f; a.re = z->re * re - z->im * im; a.im = z->re * im + z->im * re; *z = a; }
    memcpy(x, cur, sizeof x); dab_fft(x, t->tmp, t->w, 1); memcpy(o, x + DAB_N - DAB_TG, sizeof(cf) * DAB_TG); memcpy(o + DAB_TG, x, sizeof x);
  }
}
static size_t tx_iq(tx_t *t, uint8_t *out, size_t cap) {   /* next frame through the channel; returns samples */
  size_t n = 0; static cf b[DAB_FRAME + 4096]; double step = 1 + t->ch.ppm * 1e-6, amp = t->ch.gain / sqrt(DAB_K), ns = sqrt(.5 * pow(10, -t->ch.snr_db / 10)) * t->ch.gain; int i;
  memcpy(b, t->tail, sizeof t->tail); tx_frame(t); memcpy(b + 4096, t->fr, sizeof t->fr); memcpy(t->tail, b + DAB_FRAME, sizeof t->tail);
  for (; t->pos < DAB_FRAME && n < cap; t->pos += step, n++) { i = (int)t->pos + 2048; float fr = (float)(t->pos - floor(t->pos)); double re, im, c, s, v; int j = i - t->ch.echo_at;
    re = b[i].re + fr * (b[i + 1].re - b[i].re) + t->ch.echo * b[j].re; im = b[i].im + fr * (b[i + 1].im - b[i].im) - t->ch.echo * b[j].im * 1.0;
    if (t->ch.echo) im = b[i].im + fr * (b[i + 1].im - b[i].im) + t->ch.echo * b[j].im;
    t->ph += t->ch.hz / DAB_FS; c = cos(6.283185307179586 * t->ph); s = sin(6.283185307179586 * t->ph);
    v = (re * c - im * s) * amp + ns * gauss(t) + 127.4; out[2 * n] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v + .5); v = (re * s + im * c) * amp + ns * gauss(t) + 127.4; out[2 * n + 1] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v + .5); }
  t->pos -= DAB_FRAME; t->made++; return n;
}
