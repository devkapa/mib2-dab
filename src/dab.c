#include "dab.h"
#include <string.h>
#define PI2 6.28318530717958647692f
static float absf(float x) { return x < 0 ? -x : x; }
static int iround(float x) { return (int)(x < 0 ? x - .5f : x + .5f); }
void dab_sincos(float t, float *s, float *c) {   /* t in turns */
  int q; float x, x2; t -= (float)iround(t); q = iround(t * 4); x = (t - q * .25f) * PI2; x2 = x * x;
  float a = x * (1 - x2 / 6 * (1 - x2 / 20 * (1 - x2 / 42 * (1 - x2 / 72)))), b = 1 - x2 / 2 * (1 - x2 / 12 * (1 - x2 / 30 * (1 - x2 / 56)));
  switch (q & 3) { case 0: *s = a; *c = b; break; case 1: *s = b; *c = -a; break; case 2: *s = -a; *c = -b; break; default: *s = -b; *c = a; }
}
static float turns(float im, float re) {   /* angle / 2 pi */
  float a = absf(re), b = absf(im), z, r; if (a + b == 0) return 0; z = a > b ? b / a : a / b;
  { float z2 = z * z; r = z * (.9998660f + z2 * (-.3302995f + z2 * (.1801410f + z2 * (-.0851330f + z2 * .0208351f)))) / PI2; }
  if (b > a) r = .25f - r; if (re < 0) r = .5f - r; return im < 0 ? -r : r;
}

/* ---- transform of 2048 points: Stockham, radix 4 (five times) and radix 2 (once); loops the compiler can turn into vector code */
void dab_fft(cf *restrict in, cf *restrict t, const cf *w, int inv) {
  cf *x = in, *y = t; int n = DAB_N, s = 1; const float sg = inv ? -1.f : 1.f;
  while (n > 1) {
    if (n == 2) { int q; const cf *a = x, *b = x + s; cf *restrict o = y; for (q = 0; q < s; q++) { cf u = a[q], v = b[q]; o[q].re = u.re + v.re; o[q].im = u.im + v.im; o[q + s].re = u.re - v.re; o[q + s].im = u.im - v.im; } n = 1; s *= 2; }
    else {
      int m = n / 4, p, q;
      for (p = 0; p < m; p++) {
        cf w1 = w[p * s], w2 = w[2 * p * s], w3 = w[3 * p * s]; const cf *a = x + s * p, *b = a + s * m, *c = b + s * m, *d = c + s * m; cf *restrict o = y + 4 * s * p;
        w1.im *= sg; w2.im *= sg; w3.im *= sg;
        for (q = 0; q < s; q++) {
          float ar = a[q].re + c[q].re, ai = a[q].im + c[q].im, br = a[q].re - c[q].re, bi = a[q].im - c[q].im;
          float cr = b[q].re + d[q].re, ci = b[q].im + d[q].im, dr = sg * (b[q].im - d[q].im), di = sg * (d[q].re - b[q].re);   /* -j (b - d) */
          float er = br + dr, ei = bi + di, fr = ar - cr, fi = ai - ci, gr = br - dr, gi = bi - di;
          o[q].re = ar + cr; o[q].im = ai + ci;
          o[q + s].re = er * w1.re - ei * w1.im; o[q + s].im = er * w1.im + ei * w1.re;
          o[q + 2 * s].re = fr * w2.re - fi * w2.im; o[q + 2 * s].im = fr * w2.im + fi * w2.re;
          o[q + 3 * s].re = gr * w3.re - gi * w3.im; o[q + 3 * s].im = gr * w3.im + gi * w3.re;
        }
      }
      n /= 4; s *= 4;
    }
    { cf *z = x; x = y; y = z; }
  }
  if (x != in) memcpy(in, x, sizeof(cf) * DAB_N);
}

/* ---- tables of the standard */
static const uint8_t H[4][16] = { { 0,2,0,0,0,0,1,1,2,0,0,0,2,2,1,1 }, { 0,3,2,3,0,1,3,0,2,1,2,3,2,3,3,0 }, { 0,0,0,2,0,2,1,3,2,2,0,2,2,0,1,3 }, { 0,1,2,1,0,3,3,2,2,3,2,1,2,1,3,2 } };
static const uint8_t NN[48] = { 1,2,0,1,3,2,2,3,2,1,2,3,1,2,3,3,2,2,2,1,1,3,1,2, 3,1,1,1,2,2,1,0,2,2,3,3,0,2,1,3,3,3,3,0,3,0,1,1 };
const uint8_t dab_delay[16] = { 0,8,4,12,2,10,6,14,1,9,5,13,3,11,7,15 };
void dab_tables(cf *w, cf *ref, int16_t *car) {
  int i, k, p = 0, n = 0; static const float re[4] = { 1, 0, -1, 0 }, im[4] = { 0, 1, 0, -1 };
  for (i = 0; i < DAB_N; i++) { float s, c; dab_sincos((float)i / DAB_N, &s, &c); w[i].re = c; w[i].im = -s; }
  memset(ref, 0, sizeof(cf) * DAB_N);
  for (k = -768; k <= 768; k++) if (k) { int b = k < 0 ? (k + 768) / 32 : 24 + (k - 1) / 32, j = k < 0 ? (k + 768) % 32 : (k - 1) % 32, h = b < 24 ? b & 3 : (4 - (b & 3)) & 3, v = (H[h][j & 15] + NN[b]) & 3; ref[k & 2047].re = re[v]; ref[k & 2047].im = im[v]; }
  for (i = 0; i < DAB_N; i++) { if (p >= 256 && p <= 1792 && p != 1024) car[n++] = (int16_t)((p - 1024) & 2047); p = (13 * p + 511) & 2047; }
}
int dab_punct(int pi, int bit) {   /* is this bit of a 32-bit group sent? */
  static const uint8_t order[8] = { 0, 4, 2, 6, 1, 5, 3, 7 }; int g = bit >> 2, b = bit & 3; return b == 0 || order[g] + 8 * (b - 1) < pi;
}
int dab_plan(const dab_sub *s, int l[2], int pi[2]) {
  static const uint8_t A[4][2] = { {24,23}, {14,13}, {8,7}, {3,2} }, B[4][2] = { {10,9}, {6,5}, {4,3}, {2,1} }; int n = s->kbps / 8, v = s->level - 1;
  if (s->uep || v < 0 || v > 3 || n < 1 || s->kbps > DAB_MAXKBPS) return -1;
  if (s->optb) { n /= 4; l[0] = 24 * n - 3; l[1] = 3; pi[0] = B[v][0]; pi[1] = B[v][1]; }
  else { pi[0] = A[v][0]; pi[1] = A[v][1]; if (v == 1) { l[0] = 2 * n - 3; l[1] = 4 * n + 3; if (n == 1) { l[0] = 5; l[1] = 1; pi[0] = 13; pi[1] = 12; } } else if (v == 3) { l[0] = 4 * n - 3; l[1] = 2 * n + 3; } else { l[0] = 6 * n - 3; l[1] = 3; } }
  return s->kbps * 24;
}
uint16_t dab_crc(const uint8_t *p, int n) { uint16_t c = 0xffff; int k; while (n--) { c ^= (uint16_t)(*p++ << 8); for (k = 0; k < 8; k++) c = (uint16_t)(c & 0x8000 ? c << 1 ^ 0x1021 : c << 1); } return (uint16_t)~c; }
uint16_t dab_fire(const uint8_t *p) { uint16_t c = 0; int k, n = 9; while (n--) { c ^= (uint16_t)(*p++ << 8); for (k = 0; k < 8; k++) c = (uint16_t)(c & 0x8000 ? c << 1 ^ 0x782f : c << 1); } return c; }
void dab_gf(uint8_t *e, uint8_t *l) { int i, x = 1; for (i = 0; i < 255; i++) { e[i] = e[i + 255] = (uint8_t)x; l[x] = (uint8_t)i; x <<= 1; if (x & 256) x ^= 0x11d; } e[510] = e[0]; e[511] = e[1]; l[0] = 0; }

/* ---- error correction: rate 1/4, 64 states, soft values -127..127 (positive = 0, 0 = not sent) */
static void viterbi(dab_t *d, int steps) {
  static const uint8_t G[4] = { 0x6d, 0x4f, 0x53, 0x6d }; int16_t m[2][64], sg[4][32], bm[32]; int i, k, t, cur = 0, s;
  for (k = 0; k < 4; k++) for (i = 0; i < 32; i++) sg[k][i] = __builtin_parity((unsigned)(i << 1) & G[k]) ? -1 : 1;
  for (i = 0; i < 64; i++) m[0][i] = i ? -8000 : 0;
  for (t = 0; t < steps; t++) {
    const int8_t *x = d->mother + 4 * t; int16_t a = (int16_t)(x[0] + x[3]), b = x[1], c = x[2]; const int16_t *restrict p = m[cur]; int16_t *restrict q = m[cur ^= 1]; uint8_t *restrict e = d->dec[t];
    for (i = 0; i < 32; i++) bm[i] = (int16_t)(sg[0][i] * a + sg[1][i] * b + sg[2][i] * c);
    for (i = 0; i < 32; i++) {
      int16_t u = (int16_t)(p[i] + bm[i]), v = (int16_t)(p[i + 32] - bm[i]), y = (int16_t)(p[i] - bm[i]), z = (int16_t)(p[i + 32] + bm[i]);
      q[2 * i] = u > v ? u : v; e[2 * i] = v > u; q[2 * i + 1] = y > z ? y : z; e[2 * i + 1] = z > y;
    }
    if ((t & 15) == 15) { int16_t lo = q[0]; for (i = 1; i < 64; i++) lo = q[i] < lo ? q[i] : lo; for (i = 0; i < 64; i++) q[i] = (int16_t)(q[i] - lo); }
  }
  for (s = 0, t = steps - 1; t >= 0; t--) { d->bits[t] = s & 1; s = s >> 1 | d->dec[t][s] << 5; }
}
static const int8_t *spread(int8_t *o, const int8_t *in, int blocks, int pi) { int b, i; for (b = 0; b < blocks * 4; b++) for (i = 0; i < 32; i++) *o++ = dab_punct(pi, i) ? *in++ : 0; return in; }
static void decode(dab_t *d, const int8_t *in, const int l[2], const int pi[2], uint8_t *out) {   /* -> bytes, energy dispersal taken out */
  int n = (l[0] + l[1]) * 32, i; int8_t *o = d->mother; in = spread(o, in, l[0], pi[0]); in = spread(o + l[0] * 128, in, l[1], pi[1]); o += n * 4;
  for (i = 0; i < 24; i++) o[i] = i & 2 ? 0 : *in++;
  viterbi(d, n + 6); for (i = 0; i < n; i += 8) { int k, v = 0; for (k = 0; k < 8; k++) v = v << 1 | (d->bits[i + k] ^ d->prbs[i + k]); out[i / 8] = (uint8_t)v; }
}

/* ---- the ensemble's description */
static dab_svc *svc(dab_t *d, uint32_t sid, int add) { int i; for (i = 0; i < d->nsvc; i++) if (d->svc[i].sid == sid) return d->svc + i; if (!add || d->nsvc == DAB_MAXSVC) return 0; memset(d->svc + i, 0, sizeof *d->svc); d->svc[i].sid = sid; d->nsvc++; return d->svc + i; }
static void label(char *o, const uint8_t *p) { int n = 16; memcpy(o, p, 16); while (n && (o[n - 1] == ' ' || !o[n - 1])) n--; o[n] = 0; }   /* EBU Latin; the caller converts */
static void fig0(dab_t *d, int ext, int pd, const uint8_t *p, int n) {
  int i = 0;
  if (ext == 0 && n >= 2) d->eid = (uint16_t)(p[0] << 8 | p[1]);
  else if (ext == 1) while (i + 3 <= n) {
    dab_sub s, *q = d->sub + (p[i] >> 2); memset(&s, 0, sizeof s); s.start = (uint16_t)((p[i] & 3) << 8 | p[i + 1]);
    if (p[i + 2] & 0x80) { if (i + 4 > n) return; static const uint8_t A[4] = { 12, 8, 6, 4 }, B[4] = { 27, 21, 18, 15 }; int o = p[i + 2] >> 4 & 7; s.level = (uint8_t)((p[i + 2] >> 2 & 3) + 1); s.size = (uint16_t)((p[i + 2] & 3) << 8 | p[i + 3]); s.optb = o == 1;
      s.kbps = (uint16_t)(o == 0 ? s.size / A[s.level - 1] * 8 : o == 1 ? s.size / B[s.level - 1] * 32 : 0); i += 4; }
    else { s.uep = 1; i += 3; }
    s.used = 1; *q = s;
  }
  else if (ext == 2) while (i + (pd ? 5 : 3) <= n) {
    uint32_t sid = pd ? (uint32_t)p[i] << 24 | (uint32_t)p[i + 1] << 16 | (uint32_t)p[i + 2] << 8 | p[i + 3] : (uint32_t)(p[i] << 8 | p[i + 1]); int c; i += pd ? 4 : 2; c = p[i++] & 15;
    for (; c-- && i + 2 <= n; i += 2) if (p[i] >> 6 == 0 && p[i + 1] & 2) { dab_svc *s = svc(d, sid, 1); if (s) { s->sub = p[i + 1] >> 2; s->plus = (p[i] & 63) == 63; s->has_audio = 1; } }   /* primary audio */
  }
  else if (ext == 9 && n >= 3) d->ecc = p[1];
}
static void fib(dab_t *d, const uint8_t *p) {
  int i = 0; if (dab_crc(p, 30) != (p[30] << 8 | p[31])) { d->fib_bad++; return; } d->fib_ok++;
  while (i < 30 && p[i] != 0xff) {
    int t = p[i] >> 5, n = p[i] & 31; const uint8_t *q = p + i + 1; i += 1 + n; if (i > 30 || !n) return;
    if (t == 0) { if (!(q[0] & 0xc0)) fig0(d, q[0] & 31, q[0] >> 5 & 1, q + 1, n - 1); }   /* this ensemble, now */
    else if (t == 1 && !(q[0] & 8)) { int e = q[0] & 7; if (e == 0 && n >= 21) { label(d->label, q + 3); d->has_label = 1; }
      if ((e == 1 && n >= 21) || (e == 5 && n >= 23)) { uint32_t sid = e == 1 ? (uint32_t)(q[1] << 8 | q[2]) : (uint32_t)q[1] << 24 | (uint32_t)q[2] << 16 | (uint32_t)q[3] << 8 | q[4]; dab_svc *s = svc(d, sid, 1); if (s) { label(s->label, q + (e == 1 ? 3 : 5)); s->has_label = 1; } } }
  }
}
int dab_select(dab_t *d, uint32_t sid) {
  int l[2], pi[2]; dab_svc *s = svc(d, sid, 0); if (!s || !s->has_audio || !s->plus || !d->sub[s->sub].used || dab_plan(d->sub + s->sub, l, pi) < 0 || d->sub[s->sub].start + d->sub[s->sub].size > 864) return -1;
  if (d->sub[s->sub].size * 64 > DAB_CIFBITS / 2) return -1;
  d->sel = s->sub; d->cur = d->sub[s->sub]; d->cifs = d->sfn = d->sfsync = 0; return 0;
}

/* ---- DAB+: five logical frames make a superframe, repaired by Reed-Solomon (120,110) */
static uint8_t mul(const dab_t *d, uint8_t a, uint8_t b) { return a && b ? d->gexp[d->glog[a] + d->glog[b]] : 0; }
static int rs_fix(dab_t *d, uint8_t *c, int st) {   /* 120 bytes, st apart; returns corrections or -1 */
  uint8_t s[10], L[11] = { 1 }, B[11] = { 1 }, T[11], O[10]; int i, j, any = 0, len = 0, m = 1, found = 0; uint8_t b = 1;
  for (j = 0; j < 10; j++) { uint8_t v = 0; for (i = 0; i < 120; i++) v = (uint8_t)(mul(d, v, d->gexp[j]) ^ c[i * st]); s[j] = v; any |= v; }
  if (!any) return 0;
  for (i = 0; i < 10; i++) {
    uint8_t e = s[i], f; for (j = 1; j <= len; j++) e ^= mul(d, L[j], s[i - j]); if (!e) { m++; continue; }
    f = mul(d, e, d->gexp[255 - d->glog[b]]); memcpy(T, L, 11); for (j = 0; j + m < 11; j++) L[j + m] ^= mul(d, f, B[j]);
    if (2 * len <= i) { len = i + 1 - len; memcpy(B, T, 11); b = e; m = 1; } else m++;
  }
  if (len > 5) return -1;
  for (i = 0; i < 10; i++) { O[i] = 0; for (j = 0; j <= i; j++) O[i] ^= mul(d, L[j], s[i - j]); }
  uint8_t at[5], by[5];
  for (i = 0; i < 120; i++) {   /* byte i is the coefficient of x^(119-i) */
    int xi = (255 - (119 - i)) % 255; uint8_t v = 0, o = 0, dv = 0; for (j = 0; j <= len; j++) if (L[j]) { uint8_t z = d->gexp[(d->glog[L[j]] + j * xi) % 255]; v ^= z; if (j & 1) dv ^= z; }
    if (v) continue; if (found == 5 || !dv) return -1; for (j = 0; j < 10; j++) if (O[j]) o ^= d->gexp[(d->glog[O[j]] + j * xi) % 255];
    at[found] = (uint8_t)i; by[found++] = mul(d, o, d->gexp[255 - d->glog[dv]]);   /* first root alpha^0: value = X * O / (X * L') */
  }
  if (found != len) return -1; for (i = 0; i < found; i++) c[at[i] * st] ^= by[i]; return found;
}
static void superframe(dab_t *d) {
  static uint8_t f[DAB_MAXKBPS * 15]; int fb = d->cur.kbps * 3, s = d->cur.kbps / 8, i, na, total = 110 * s, at[7], fixed = 0;
  for (i = 0; i < 5; i++) memcpy(f + i * fb, d->sf[(d->sfn + i) % 5], (size_t)fb);
  if (!d->sfsync && ((!f[0] && !f[1]) || dab_fire(f + 2) != (f[0] << 8 | f[1]))) { static uint8_t g[DAB_MAXKBPS * 15]; memcpy(g, f, (size_t)fb * 5); for (i = 0; i < s; i++) if (rs_fix(d, g + i, s) < 0) return; if ((!g[0] && !g[1]) || dab_fire(g + 2) != (g[0] << 8 | g[1])) return; }
  for (i = 0; i < s; i++) { int r = rs_fix(d, f + i, s); if (r > 0) fixed += r; }
  d->rs_fixed += (uint32_t)fixed;
  if ((!f[0] && !f[1]) || dab_fire(f + 2) != (f[0] << 8 | f[1])) { d->sf_bad++; if (d->sfsync && ++d->sfsync > 4) d->sfsync = 0; d->cifs = d->sfsync ? -5 : d->cifs; return; }
  d->sfsync = 1; d->cifs = -5; d->sf_ok++;   /* the next one is complete after five more */
  d->aac.dac48 = f[2] >> 6 & 1; d->aac.sbr = f[2] >> 5 & 1; d->aac.stereo = f[2] >> 4 & 1; d->aac.ps = f[2] >> 3 & 1; d->aac.surround = f[2] & 7;
  na = d->aac.dac48 ? d->aac.sbr ? 3 : 6 : d->aac.sbr ? 2 : 4; at[0] = d->aac.dac48 ? d->aac.sbr ? 6 : 11 : d->aac.sbr ? 5 : 8; at[na] = total;
  for (i = 1; i < na; i++) { int b = 24 + (i - 1) * 12; at[i] = b & 4 ? (f[b / 8] & 15) << 8 | f[b / 8 + 1] : f[b / 8] << 4 | f[b / 8 + 1] >> 4; }
  for (i = 0; i < na; i++) { int n = at[i + 1] - at[i]; if (at[i] < at[0] || at[i + 1] > total || n < 3 || dab_crc(f + at[i], n - 2) != (f[at[i + 1] - 2] << 8 | f[at[i + 1] - 1])) { d->au_bad++; if (d->on_au) d->on_au(d->arg, &d->aac, 0, 0); continue; } d->au_ok++; if (d->on_au) d->on_au(d->arg, &d->aac, f + at[i], n - 2); }
}
static void cif_done(dab_t *d) {
  int n = d->cur.size * 64, i, l[2], pi[2]; static int8_t o[DAB_CIFBITS / 2]; int now = d->picked & 15;
  memcpy(d->hist[now], d->cif, (size_t)n);
  for (i = 0; i < 16; i++) { const int8_t *h = d->hist[(now + 1 + dab_delay[i]) & 15]; int k; for (k = i; k < n; k += 16) o[k] = h[k]; }
  d->picked++; if (d->cifs >= 0 && d->cifs < 15 && !d->sfsync) { d->cifs++; return; }
  dab_plan(&d->cur, l, pi); decode(d, o, l, pi, d->sf[d->sfn]); d->sfn = (d->sfn + 1) % 5; d->cifs++;
  if (d->sfsync ? d->cifs >= 0 : d->cifs >= 20) superframe(d);
}

/* ---- one transmission frame: buf[start] is the first sample of the phase reference symbol */
static void symbol(dab_t *d, const cf *x, cf *y, float hz) {   /* take the frequency offset out, transform */
  int i, j; cf a[16], st, cur = { 1, 0 }; float s, c; for (i = 0; i < 16; i++) { dab_sincos(-hz * i / DAB_FS, &s, &c); a[i].re = c; a[i].im = s; } dab_sincos(-hz * 16 / DAB_FS, &s, &c); st.re = c; st.im = s;
  for (i = 0; i < DAB_N; i += 16) { for (j = 0; j < 16; j++) { float r = a[j].re * cur.re - a[j].im * cur.im, m = a[j].re * cur.im + a[j].im * cur.re; y[i + j].re = x[i + j].re * r - x[i + j].im * m; y[i + j].im = x[i + j].re * m + x[i + j].im * r; } c = cur.re * st.re - cur.im * st.im; cur.im = cur.re * st.im + cur.im * st.re; cur.re = c; }
  dab_fft(y, d->tmp, d->w, 0);
}
static void softbits(dab_t *d, const cf *y, const cf *z, float turn) {   /* turn: what the frequency offset adds from one symbol to the next */
  float s, c, sum = 0, g; int i; static float r[DAB_K], q[DAB_K]; dab_sincos(-turn, &s, &c);
  for (i = 0; i < DAB_K; i++) { const cf *a = y + d->car[i], *b = z + d->car[i]; float u = a->re * b->re + a->im * b->im, v = a->im * b->re - a->re * b->im; r[i] = u * c - v * s; q[i] = u * s + v * c; }
  for (i = 0; i < DAB_K; i++) sum += absf(r[i]) + absf(q[i]); g = sum > 0 ? 48.f * 2 * DAB_K / sum : 0;
  for (i = 0; i < DAB_K; i++) { float u = r[i] * g, v = q[i] * g; u = u > 127 ? 127 : u < -127 ? -127 : u; v = v > 127 ? 127 : v < -127 ? -127 : v; d->soft[i] = (int8_t)u; d->soft[i + DAB_K] = (int8_t)v; }
}
static float fine(const cf *x, int from, int to) {   /* offset in Hz, -500..500, from the guard intervals */
  float re = 0, im = 0; int l, i; for (l = from; l < to; l++) { const cf *a = x + l * DAB_TS + 60, *b = a + DAB_N; for (i = 0; i < DAB_TG - 100; i++) { re += b[i].re * a[i].re + b[i].im * a[i].im; im += b[i].im * a[i].re - b[i].re * a[i].im; } }
  return turns(im, re) * 1000;
}
static int coarse(const cf *y, const cf *ref) {   /* offset in carriers */
  int m, k, best = 0; float top = -1; for (m = -64; m <= 64; m++) { float re = 0, im = 0, e; for (k = -768; k < 768; k++) { const cf *a, *b, *r, *t; float u, v, p, q; if (k == 0 || k == -1) continue; a = y + ((k + m) & 2047); b = y + ((k + m + 1) & 2047); r = ref + (k & 2047); t = ref + ((k + 1) & 2047);
      u = b->re * a->re + b->im * a->im; v = b->im * a->re - b->re * a->im; p = t->re * r->re + t->im * r->im; q = t->im * r->re - t->re * r->im; re += u * p + v * q; im += v * p - u * q; } e = re * re + im * im; if (e > top) { top = e; best = m; } }
  return best;
}
static int timing(dab_t *d, const cf *y, float *ratio) {   /* where the first strong path lies, in samples; ratio = peak power over mean power */
  cf *t = d->y[1]; int i, p = 0; float top = 0, sum = 0; for (i = 0; i < DAB_N; i++) { t[i].re = y[i].re * d->ref[i].re + y[i].im * d->ref[i].im; t[i].im = y[i].im * d->ref[i].re - y[i].re * d->ref[i].im; }
  dab_fft(t, d->tmp, d->w, 1); for (i = 0; i < DAB_N; i++) { float e = t[i].re * t[i].re + t[i].im * t[i].im; t[i].re = e; sum += e; if (e > top) { top = e; p = i; } }
  *ratio = sum > 0 ? top * DAB_N / sum : 0; for (i = 1; i < 400; i++) if (t[(p - i) & 2047].re > top * .25f) { p -= i; break; }
  return p > 1024 ? p - 2048 : p < -1024 ? p + 2048 : p;
}
enum { EARLY = 64 };   /* the window starts this much inside the guard interval */
static int frame(dab_t *d, const cf *x) {   /* returns the timing correction; sets state 0 when the signal is gone */
  float r, hz; int move, l, need0 = -1, need1 = -1, c, ok = (int)d->fib_ok; const int off = DAB_TG - EARLY; static int8_t part[4][2304]; static const int fl[2] = { 21, 3 }, fp[2] = { 16, 15 };
  hz = d->freq + d->coarse * 1000.f; symbol(d, x + off, d->y[0], hz); move = timing(d, d->y[0], &r) - EARLY; d->snr = r;
  if (r < 20) { if (++d->lost > 3) d->state = 0; } else d->lost = 0;
  if (r < 20 || move < -700 || move > 700) move = 0;
  if (d->sel >= 0) { need0 = d->cur.start / 48; need1 = (d->cur.start + d->cur.size - 1) / 48; }   /* 48 capacity units in a symbol */
  { cf *a = d->y[0], *b = d->y[1]; int have = 0;
    for (l = 1; l < DAB_SYMS; l++) {
      int m = l - 4, s = m >= 0 ? m % 18 : -1; int want = l <= 3 || (s >= need0 && s <= need1 && need0 >= 0), before = want || (l + 1 < DAB_SYMS && need0 >= 0 && (l + 1 >= 4) && (l - 3) % 18 >= need0 && (l - 3) % 18 <= need1); cf *z;
      if (!before) { have = -1; continue; }
      if (want && have != l - 1) return move;   /* cannot happen: the symbol before was taken */
      symbol(d, x + l * DAB_TS + off, b, hz); have = l;
      if (want) { softbits(d, b, a, hz * DAB_TS / DAB_FS); if (l <= 3) memcpy(d->fic + (l - 1) * 3072, d->soft, 3072);
        else { int base = s * 48 - d->cur.start, k; for (k = 0; k < 48; k++) if (base + k >= 0 && base + k < d->cur.size) memcpy(d->cif + (base + k) * 64, d->soft + k * 64, 64); if (s == need1) cif_done(d); } }
      z = a; a = b; b = z;
    } }
  memcpy(part, d->fic, 9216); for (c = 0; c < 4; c++) { uint8_t o[96]; decode(d, part[c], fl, fp, o); for (l = 0; l < 3; l++) fib(d, o + 32 * l); }
  hz = fine(x, 1, 24); { float e = hz - d->freq; e -= 1000 * (float)iround(e / 1000); d->freq += .3f * e; if (d->freq > 500) { d->freq -= 1000; d->coarse++; } if (d->freq < -500) { d->freq += 1000; d->coarse--; } }
  d->frames++; if ((int)d->fib_ok == ok) { if (++d->deaf > 5) d->state = 0; } else d->deaf = 0; return move;
}
static int find(dab_t *d) {   /* the quietest stretch of a frame's length is the null symbol; 0 = found */
  float e = 0, all = 0, lo; int i, at = 0, n = DAB_FRAME + DAB_TNULL; const cf *b = d->buf; float r;
#define E(k) (b[k].re * b[k].re + b[k].im * b[k].im)
  for (i = 0; i < DAB_TNULL; i++) e += E(i); lo = e; for (; i < n; i++) { float v = E(i); all += v; e += v - E(i - DAB_TNULL); if (e < lo) { lo = e; at = i - DAB_TNULL + 1; } }
  if (lo * ((float)DAB_FRAME / DAB_TNULL) > .7f * all) return -1;
  d->start = at + DAB_TNULL; d->coarse = 0;
  for (n = 0; n < 2; n++) {   /* the second time from the right place: a frequency measured beside the symbols is off */
    int j, best = -1; float top = 0; b = d->buf + d->start; d->freq = fine(b, 1, 40); symbol(d, b + DAB_TG - EARLY, d->y[0], d->freq); d->coarse = coarse(d->y[0], d->ref);
    symbol(d, b + DAB_TG - EARLY, d->y[0], d->freq + 1000.f * d->coarse); i = d->start + timing(d, d->y[0], &r) - EARLY; if (r < 20) return -1;
    for (j = i - DAB_N; j <= i + DAB_N; j += DAB_N) { if (j < 0) continue; symbol(d, d->buf + j + DAB_TG - EARLY, d->y[0], d->freq + 1000.f * d->coarse); timing(d, d->y[0], &r); if (r > top) { top = r; best = j; } }   /* a window half beside the symbol gives a peak 2048 off */
    if (best < 0) return -1; d->start = best;
  }
  return 0;
}
void dab_init(dab_t *d) { int i, r = 511; memset(d, 0, sizeof *d); d->sel = -1; dab_tables(d->w, d->ref, d->car); dab_gf(d->gexp, d->glog); for (i = 0; i < (int)sizeof d->prbs; i++) { int b = (r >> 8 ^ r >> 4) & 1; d->prbs[i] = (uint8_t)b; r = (r << 1 | b) & 511; } }
void dab_feed(dab_t *d, const uint8_t *iq, size_t n) {
  const int cap = (int)(sizeof d->buf / sizeof *d->buf);
  while (n) {
    int k = cap - d->fill, i; if ((size_t)k > n) k = (int)n; { cf *o = d->buf + d->fill; for (i = 0; i < k; i++) { o[i].re = (float)iq[2 * i] - 127.4f; o[i].im = (float)iq[2 * i + 1] - 127.4f; } } d->fill += k; iq += 2 * k; n -= (size_t)k;
    for (;;) {
      if (!d->state) { if (d->fill < cap) break; if (find(d)) { int drop = DAB_FRAME; memmove(d->buf, d->buf + drop, sizeof(cf) * (size_t)(d->fill - drop)); d->fill -= drop; break; } d->state = 1; d->lost = d->deaf = 0; d->cifs = d->sfsync = 0; }
      if (d->fill < d->start + DAB_FRAME) break;
      { int next = d->start + frame(d, d->buf + d->start) + DAB_FRAME, drop = next - 1024; if (drop > d->fill) drop = d->fill; memmove(d->buf, d->buf + drop, sizeof(cf) * (size_t)(d->fill - drop)); d->fill -= drop; d->start = next - drop; }
    }
  }
}
