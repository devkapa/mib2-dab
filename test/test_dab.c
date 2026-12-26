/* The receiver against the test transmitter: every audio frame has to come out bit for bit. test_dab [frames] [case] */
#include "tx.h"
#include <stdio.h>
static tx_t T; static dab_t D; static uint8_t iq[(DAB_FRAME + 4096) * 2]; static int want, got, next, wrong, firstat;
static void au(void *a, const dab_aac *p, const uint8_t *b, int n) { if (!n) return; uint32_t s = sum32(b, n); int i; (void)a; (void)p; got++; for (i = next; i < T.nau[want]; i++) if (T.au[want][i].sum == s && T.au[want][i].len == (uint32_t)n) { if (next && i != next) wrong += i - next; if (!next) firstat = i; next = i + 1; return; } wrong++; }
int main(int c, char **v) {
  int frames = c > 1 ? atoi(v[1]) : 40, only = c > 2 ? atoi(v[2]) : -1, k, i, bad = 0;
  static const tx_stn A[TXN] = { { 0x1201, "Digital One", { 1, 0, 3, 0, 0, 48, 64 }, 1, 1 }, { 0x1202, "Digital Two", { 1, 0, 2, 0, 60, 96, 96 }, 1, 0 }, { 0x1203, "Digital Three", { 1, 0, 3, 1, 700, 72, 128 }, 0, 1 } },
    B[TXN] = { { 0x1201, "Low", { 1, 0, 2, 0, 0, 8, 8 }, 0, 1 }, { 0x1202, "Strong", { 1, 0, 1, 0, 100, 96, 64 }, 0, 0 }, { 0x1203, "Weak", { 1, 0, 4, 0, 800, 64, 128 }, 1, 1 } };
  static const struct { const char *name; const tx_stn *st; int want; tx_chan ch; int must; } C[] = {
    { "clean", A, 0, { 40, 0, 0, 0, 0, 40 }, 1 }, { "clean, station 2, protection 2-A", A, 1, { 40, 0, 0, 0, 0, 40 }, 1 }, { "clean, station 3, protection 3-B", A, 2, { 40, 0, 0, 0, 0, 40 }, 1 },
    { "8 kbit/s, 2-A", B, 0, { 40, 0, 0, 0, 0, 40 }, 1 }, { "1-A", B, 1, { 40, 0, 0, 0, 0, 40 }, 1 }, { "4-A at the end of the frame", B, 2, { 40, 0, 0, 0, 0, 40 }, 1 },
    { "10 dB noise, +310 Hz", A, 0, { 10, 310, 0, 0, 0, 30 }, 1 }, { "cheap stick: 60 ppm, +12.4 kHz", A, 0, { 14, 12430, 60, 0, 0, 30 }, 1 }, { "other way: -60 ppm, -12.6 kHz", A, 1, { 14, -12570, -60, 0, 0, 30 }, 1 },
    { "echo 0.7 after 200 samples", A, 0, { 15, 150, 5, .7, 200, 30 }, 1 }, { "quiet signal (few steps of the converter)", A, 0, { 20, 0, 0, 0, 0, 3 }, 1 }, { "noise only", A, 0, { -40, 0, 0, 0, 0, .3 }, 0 } };
  for (k = 0; k < (int)(sizeof C / sizeof *C); k++) {
    if (only >= 0 && k != only) continue; tx_init(&T, C[k].st, &C[k].ch, 88172645463325252ull + (unsigned)k); T.pos = 70000 + k * 9001; dab_init(&D); D.on_au = au; want = C[k].want; got = next = wrong = firstat = 0; int sel = -1, selat = 0;
    for (i = 0; i < frames; i++) { size_t n = tx_iq(&T, iq, DAB_FRAME + 4096), p = 0; while (p < n) { size_t m = n - p > 16384 ? 16384 : n - p; dab_feed(&D, iq + 2 * p, m); p += m; if (sel < 0 && !(sel = dab_select(&D, C[k].st[want].sid))) selat = i; } }
    dab_svc *s = 0; for (i = 0; i < D.nsvc; i++) if (D.svc[i].sid == C[k].st[want].sid) s = D.svc + i;
    int per = C[k].st[want].dac48 ? C[k].st[want].sbr ? 3 : 6 : C[k].st[want].sbr ? 2 : 4, need = (frames - selat - 12) * 4 / 5 * per, ok = C[k].must ? got >= need && !wrong && s && s->has_label && !strcmp(s->label, C[k].st[want].name) && D.has_label && !strcmp(D.label, "Test ensemble") && D.eid == 0x1001 : !got && !D.nsvc;
    printf("%s %-42s frames %u, FIB %u/%u bad, audio %d (need %d) wrong %d, repaired %u, offset %.0f Hz, peak %.0f\n", ok ? "ok    " : "FAILED", C[k].name, D.frames, D.fib_ok, D.fib_bad, got, C[k].must ? need : 0, wrong, D.rs_fixed, D.freq + D.coarse * 1000.f, D.snr); bad += !ok;
  }
  if (only < 0 || only == 100) {   /* weaker and weaker: audio that comes out has to be right (every frame has a check sum), Reed-Solomon has to do work */
    double db; for (db = 9; db >= 3; db -= 1) { tx_chan ch = { db, 200, 10, 0, 0, 30 }; int n0; tx_init(&T, A, &ch, 7 + (uint64_t)db); dab_init(&D); D.on_au = au; want = 0; got = next = wrong = 0; int sel = -1; for (i = 0; i < frames; i++) { n0 = (int)tx_iq(&T, iq, DAB_FRAME + 4096); dab_feed(&D, iq, (size_t)n0); if (sel) sel = dab_select(&D, 0x1201); }
      printf("       %.0f dB: FIB %u/%u bad, audio %d, missing in between %d, repaired bytes %u, bad superframes %u\n", db, D.fib_ok, D.fib_bad, got, wrong, D.rs_fixed, D.sf_bad); if (db >= 8 && (wrong || !got)) { bad++; printf("FAILED at %.0f dB\n", db); } }
  }
  if (only < 0 || only == 102) {   /* switched on at any moment, also in the silence before the signal: locked within 3 frames */
    int worst = 0; for (k = 0; k < 24; k++) { tx_chan ch = { 12, -900 + 83 * k, 0, 0, 0, 30 }; tx_init(&T, A, &ch, 500 + (uint64_t)k); T.pos = k * 8192; dab_init(&D); for (i = 0; i < 12 && !D.fib_ok; i++) dab_feed(&D, iq, tx_iq(&T, iq, DAB_FRAME + 4096)); if (i > worst) worst = i; }
    printf("%s start at 24 places in the frame: names after at most %d frames\n", worst <= 5 ? "ok    " : "FAILED", worst); bad += worst > 5;
  }
  if (only < 0 || only == 101) {   /* tunnel: 12 frames of noise, then the signal again; then another station */
    tx_chan ch = { 20, -400, 20, 0, 0, 30 }; int phase[3] = { 0, 0, 0 }, before; tx_init(&T, A, &ch, 99); dab_init(&D); D.on_au = au; want = 0; got = next = wrong = 0; int sel = -1;
    for (i = 0; i < 100; i++) { size_t n = tx_iq(&T, iq, DAB_FRAME + 4096), j; if (i >= 30 && i < 42) for (j = 0; j < 2 * n; j++) iq[j] = (uint8_t)(120 + (rnd(&T) & 15)); if (i == 72) { want = 1; next = 0; wrong = 0; if (dab_select(&D, 0x1202)) bad++; } before = got; dab_feed(&D, iq, n); if (sel) sel = dab_select(&D, 0x1201); phase[i < 42 ? 0 : i < 72 ? 1 : 2] += got - before; }
    int ok = phase[0] > 25 && phase[1] > 30 && phase[2] > 60 && !wrong; printf("%s tunnel and change of station: audio %d before, %d after, %d of the other\n", ok ? "ok    " : "FAILED", phase[0], phase[1], phase[2]); bad += !ok;
  }
  return bad != 0;
}
