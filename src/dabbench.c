/* dabbench <file.iq> <station id, hex> [repeats]: decodes a recording and says how much processor time that took. Reads one file, writes nothing. */
#include "dab.h"
#ifdef SOUND
#include "dabaudio.h"
static dab_audio A; static uint32_t pn, cross[2]; static int16_t last[2]; static uint64_t en[2];
static void pcm(void *a, const int16_t *p, int n, int rate) { int c; (void)a; (void)rate; for (; n--; p += 2, pn++) for (c = 0; c < 2; c++) { en[c] += (uint64_t)((int32_t)p[c] * p[c]); cross[c] += last[c] < 0 && p[c] >= 0; last[c] = p[c]; } }
#endif
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <time.h>
static dab_t D; static uint32_t sum = 2166136261u, aus;
static void au(void *a, const dab_aac *p, const uint8_t *b, int n) { (void)a; (void)p;
#ifdef SOUND
  dab_audio_frame(&A, p, b, n);
#endif
  aus += n > 0; while (n--) sum = (sum ^ *b++) * 16777619u; }
int main(int c, char **v) {
  static uint8_t b[65536]; uint32_t sid; int rep, i, sel = -1; clock_t t = 0; uint64_t samples = 0;
  if (c < 3) { printf("dabbench <file.iq> <station id> [repeats]\n"); return 2; }
  sid = (uint32_t)strtoul(v[2], 0, 16); rep = c > 3 ? atoi(v[3]) : 1; dab_init(&D); D.on_au = au;
#ifdef SOUND
  A.pcm = pcm;
#endif
 
  while (rep--) { int fd = open(v[1], O_RDONLY), n; if (fd < 0) { printf("cannot open %s\n", v[1]); return 1; }
    while ((n = (int)read(fd, b, sizeof b)) > 0) { clock_t a = clock(); dab_feed(&D, b, (size_t)n / 2); if (sel) sel = dab_select(&D, sid); t += clock() - a; samples += (uint64_t)(n / 2); } close(fd); }
  { unsigned ms = (unsigned)(t / (CLOCKS_PER_SEC / 1000)), len = (unsigned)(samples / 2048);
    printf("ensemble %s, %d stations\n", D.label, D.nsvc); for (i = 0; i < D.nsvc; i++) printf("  %x %s, %d kbit/s\n", (unsigned)D.svc[i].sid, D.svc[i].label, D.sub[D.svc[i].sub].kbps);
    printf("frames %u, FIB %u good %u bad, audio frames %u, sum %08x\n", (unsigned)D.frames, (unsigned)D.fib_ok, (unsigned)D.fib_bad, (unsigned)aus, (unsigned)sum);
#ifdef SOUND
    if (pn) printf("sound %u samples at %d Hz, %u lost frames; left mean square %u, %u Hz; right %u, %u Hz\n", (unsigned)pn, A.rate, (unsigned)A.bad, (unsigned)(en[0] / pn), (unsigned)((uint64_t)cross[0] * (unsigned)A.rate / pn), (unsigned)(en[1] / pn), (unsigned)((uint64_t)cross[1] * (unsigned)A.rate / pn));
#endif
    printf("%u ms of processor time for %u ms of radio = %u %% of one core\n", ms, len, len ? ms * 100 / len : 0); }
  return aus ? 0 : 1;
}
