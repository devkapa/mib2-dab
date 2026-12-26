/* DAB / DAB+ receiver core: 2.048 MS/s I/Q in, station names and AAC access units out. Transmission mode I.
 * Written for this project from ETSI EN 300 401 and TS 102 563. No memory allocation, no I/O, no maths library. */
#ifndef DAB_H
#define DAB_H
#include <stdint.h>
#include <stddef.h>
enum { DAB_FS = 2048000, DAB_N = 2048, DAB_K = 1536, DAB_TG = 504, DAB_TS = 2552, DAB_TNULL = 2656, DAB_SYMS = 76, DAB_FRAME = 196608,
       DAB_CIFBITS = 55296, DAB_MAXSUB = 64, DAB_MAXSVC = 64, DAB_MAXKBPS = 192 };
typedef struct { float re, im; } cf;
typedef struct { uint8_t used, uep, level, optb; uint16_t start, size, kbps; } dab_sub;   /* capacity units; level 1..4 */
typedef struct { uint32_t sid; char label[17]; uint8_t has_label, plus, sub, has_audio; } dab_svc;
typedef struct { uint8_t dac48, sbr, stereo, ps, surround; } dab_aac;   /* stream parameters of a superframe */
typedef struct {
  /* frame-by-frame state */
  int state, start, fill, lost, deaf, picked; float freq; int coarse; float snr;      /* freq: offset in Hz still to be taken out */
  uint32_t frames, fib_ok, fib_bad, sf_ok, sf_bad, au_ok, au_bad, rs_fixed;
  /* ensemble */
  uint16_t eid; uint8_t ecc; char label[17]; uint8_t has_label; dab_sub sub[DAB_MAXSUB]; dab_svc svc[DAB_MAXSVC]; int nsvc;
  /* the selected station */
  int sel; dab_sub cur; int cifs; uint8_t sf[5][DAB_MAXKBPS * 3]; int sfn, sfsync; dab_aac aac;
  void (*on_au)(void *, const dab_aac *, const uint8_t *, int);   /* length 0: this frame was lost */
  void *arg;
  /* working memory */
  cf buf[DAB_FRAME * 2 + 8192]; cf y[2][DAB_N]; cf ref[DAB_N], w[DAB_N], tmp[DAB_N]; int16_t car[DAB_K];
  int8_t soft[DAB_K * 2], fic[9216], hist[16][DAB_CIFBITS / 2], cif[DAB_CIFBITS / 2], mother[(DAB_MAXKBPS * 24 + 6) * 4];
  uint8_t dec[DAB_MAXKBPS * 24 + 6][64], bits[DAB_MAXKBPS * 24 + 6], prbs[DAB_MAXKBPS * 24], gexp[512], glog[256];
} dab_t;
void dab_init(dab_t *);
void dab_feed(dab_t *, const uint8_t *iq, size_t samples);      /* unsigned 8-bit I,Q pairs, as an RTL2832U gives them */
int  dab_select(dab_t *, uint32_t sid);                         /* 0 = playing from now on, -1 = not (yet) known or not DAB+ with equal protection */
/* shared with the test signal */
void dab_fft(cf *x, cf *tmp, const cf *w, int inverse);
void dab_tables(cf *w, cf *ref, int16_t *car);
void dab_sincos(float turns, float *s, float *c);
int  dab_plan(const dab_sub *, int l[2], int pi[2]);            /* protection profile; returns data bits per CIF or -1 */
int  dab_punct(int pi, int bit);
uint16_t dab_crc(const uint8_t *, int), dab_fire(const uint8_t *);
void dab_gf(uint8_t *gexp, uint8_t *glog);
extern const uint8_t dab_delay[16];
#endif
