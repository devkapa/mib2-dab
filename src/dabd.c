/* dabd [-p port] [-s usb | usb:<USB host> | address:port] [-b 0/1] [-a sound route] [-w file] [-o order]: the DAB+ receiver program. Takes the radio signal (2.048 MS/s I/Q) from a USB stick with an RTL2832U
 * (-s usb; -b 1 feeds an aerial with amplifier through the stick, if it can) or from a server that speaks rtl_tcp,
 * finds the stations of Band III, decodes one and plays it. It is told what to do over 127.0.0.1:<port> (5393), one line each:
 *   scan | tune <kHz> | play <kHz> <station id, hex> | stop | mute 0/1 | list
 * and tells: source 0/1 | scan <kHz> | scan done | ensemble <kHz> <id> <ecc> <name> | station <kHz> <id> <kbit/s> <name> | sync 0/1 <kHz> | playing <kHz> <id> |
 *   sound <Hz> <stereo> <kbit/s> | failed <kHz> <id> | gap <count>
 * -o: an order carried out at the start. -w: write the sound as raw 16-bit stereo to a file, at the pace of the format (for tests). Stores nothing else. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <pthread.h>
#include <dlfcn.h>
#include <time.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "dab.h"
#include "dabaudio.h"
#include "stick.h"
#include "usb/libusb.h"
#define LOAD(x) __atomic_load_n(&(x), __ATOMIC_ACQUIRE)
#define STORE(x, v) __atomic_store_n(&(x), v, __ATOMIC_RELEASE)
static uint32_t ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint32_t)t.tv_sec * 1000u + (uint32_t)t.tv_nsec / 1000000u; }

/* ---- what is told to the one who asked */
static int client = -1, lock_; static void lock(void) { while (__atomic_exchange_n(&lock_, 1, __ATOMIC_ACQUIRE)) usleep(500); } static void unlock(void) { STORE(lock_, 0); }
#define tell(...) do { char l_[128]; int n_ = snprintf(l_, sizeof l_, __VA_ARGS__); if (n_ > (int)sizeof l_ - 1) n_ = sizeof l_ - 1; lock(); if (client >= 0) send(client, l_, (size_t)n_, 0); unlock(); } while (0)

/* ---- orders, taken by the decoder's thread */
enum { O_NONE, O_SCAN, O_TUNE, O_PLAY, O_STOP }; static volatile int o_what, o_khz; static volatile uint32_t o_sid; static int o_no, muted, list_no;
static void order(int what, int khz, uint32_t sid) { lock(); o_what = what; o_khz = khz; o_sid = sid; o_no++; unlock(); }

/* ---- the radio signal: one thread fills the ring, the decoder empties it */
#define IQN (8u << 20)
static uint8_t iq[IQN]; static uint32_t iqw, iqr; static int src = -1, linked, now_khz; static uint32_t s_addr_ = 0x7f000001; static int s_port = 1234; static uint32_t dropped; static int usb, power;
static void ask(int c, uint32_t v) { if (usb) { if (c == 1) stick_tune(v); return; } uint8_t b[5] = { (uint8_t)c, (uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v }; if (LOAD(linked)) send(src, b, 5, 0); }
static void addr(struct sockaddr_in *a, uint32_t ip, int port) { memset(a, 0, sizeof *a);
#ifndef __linux__
  a->sin_len = sizeof *a;
#endif
  a->sin_family = AF_INET; a->sin_port = htons((uint16_t)port); a->sin_addr.s_addr = htonl(ip); }
static void from_stick(const uint8_t *b, uint32_t n) { uint32_t w = iqw, at = w % IQN, a = IQN - at; if (IQN - (w - LOAD(iqr)) <= n) { dropped += n; return; } if (a > n) a = n; memcpy(iq + at, b, a); memcpy(iq, b + a, n - a); STORE(iqw, w + n); }
static void stick_up(void) { STORE(linked, 1); if (LOAD(now_khz)) stick_tune((uint32_t)LOAD(now_khz) * 1000u); tell("source 1\n"); }
static void *listen_in(void *x) { (void)x;
  while (usb) { stick_run(DAB_FS, power, from_stick, stick_up); if (LOAD(linked)) { STORE(linked, 0); tell("source 0\n"); } sleep(1); }
  for (;;) { struct sockaddr_in a; uint8_t h[12]; int n = 0, k; static uint8_t waste[65536]; addr(&a, s_addr_, s_port); src = socket(AF_INET, SOCK_STREAM, 0); if (src < 0 || connect(src, (void *)&a, sizeof a)) { if (src >= 0) close(src); sleep(2); continue; }
    while (n < 12 && (k = (int)recv(src, h + n, (size_t)(12 - n), 0)) > 0) n += k; if (n < 12 || memcmp(h, "RTL0", 4)) { close(src); sleep(2); continue; }
    STORE(linked, 1); ask(2, DAB_FS); ask(3, 0); ask(8, 1); if (LOAD(now_khz)) ask(1, (uint32_t)LOAD(now_khz) * 1000u); tell("source 1\n");   /* sample rate, automatic gain */
    for (n = 0;;) { uint32_t w = iqw, room = IQN - (w - LOAD(iqr)), at = w % IQN, z = IQN - at; if (z > sizeof waste) z = sizeof waste; if (room <= z) { k = (int)recv(src, waste, sizeof waste & ~1u, 0); if (k <= 0) break; dropped += (uint32_t)k; n ^= k & 1; if (n) { if (recv(src, waste, 1, 0) != 1) break; n = 0; } continue; }
      k = (int)recv(src, iq + at, z, 0); if (k <= 0) break; if (k & 1) { if (recv(src, iq + at + k, 1, 0) != 1) break; k++; } STORE(iqw, w + (uint32_t)k); }
    STORE(linked, 0); close(src); tell("source 0\n"); }
}

/* ---- sound: a ring of stereo samples, played by its own thread */
#define PCMN 131072u
static int16_t pcm[PCMN][2]; static uint32_t pcmw, pcmr; static int rate = 48000, on, turn; static uint32_t gaps; static const char *route = "MPL5", *tofile;
static struct { void *lib, *h; int (*open)(void **, const char *), (*info)(void *, const uint32_t *), (*write)(void *, const void *, uint32_t, const void *, uint32_t), (*close)(void *); int fd; uint32_t t0; uint64_t n; uint32_t m[16]; } S;
static int s_open(int hz) { uint32_t w[3] = { (uint32_t)hz, 2, 2 };
  if (tofile) { if (S.fd <= 0) S.fd = open(tofile, O_WRONLY | O_CREAT | O_TRUNC, 0644); S.t0 = ms(); S.n = 0; return S.fd > 0 ? 0 : -1; }
  if (!S.lib) { S.lib = dlopen("libnvaudio.so", RTLD_LAZY); if (!S.lib) return -1; S.open = (int (*)(void **, const char *))dlsym(S.lib, "nvaudio_pcm_open"); S.info = (int (*)(void *, const uint32_t *))dlsym(S.lib, "nvaudio_set_pcm_info"); S.write = (int (*)(void *, const void *, uint32_t, const void *, uint32_t))dlsym(S.lib, "nvaudio_pcm_write"); S.close = (int (*)(void *))dlsym(S.lib, "nvaudio_pcm_close"); }
  if (!S.open || !S.info || !S.write || !S.close || S.open(&S.h, route)) return -1; if (S.info(S.h, w)) { S.close(S.h); return -1; } return 0; }
static void s_write(const void *b, int frames, int hz) { if (tofile) { uint32_t t; if (write(S.fd, b, (size_t)frames * 4) < 0) return; S.n += (uint64_t)frames; t = (uint32_t)(S.n * 1000 / (unsigned)hz); while ((int)(t - (ms() - S.t0)) > 40) usleep(5000); } else S.write(S.h, b, (uint32_t)frames * 4, S.m, 1); }
static void s_close(void) { if (!tofile) S.close(S.h); }
static void *play(void *x) { int up = 0, hz = 0, run = 0, mine = 0, dry = 0; (void)x;
  for (;;) { uint32_t r = pcmr, have = LOAD(pcmw) - r; int want = LOAD(on) && !LOAD(muted);
    if (!want || mine != LOAD(turn) || (up && hz != LOAD(rate))) { mine = LOAD(turn); if (up) s_close(); up = run = 0; STORE(pcmr, LOAD(pcmw)); usleep(10000); if (!want) continue; }
    if (!run) { if (have < (uint32_t)LOAD(rate) / 4) { usleep(10000); continue; } if (!up) { hz = LOAD(rate); if (s_open(hz)) { sleep(1); continue; } up = 1; } run = 1; }   /* a quarter of a second in hand before it starts */
    if (have < 512) { if (++dry > 12) { dry = 0; run = 0; gaps++; tell("gap %u\n", (unsigned)gaps); } usleep(5000); continue; }
    dry = 0; { int16_t b[512][2]; int i; for (i = 0; i < 512; i++) { b[i][0] = pcm[(r + (uint32_t)i) % PCMN][0]; b[i][1] = pcm[(r + (uint32_t)i) % PCMN][1]; } STORE(pcmr, r + 512); s_write(b, 512, hz); } }
}

/* ---- the decoder */
static dab_t D; static dab_audio A; static int now_kbps, said, o_seen; static uint32_t now_sid;
static void heard(void *a, const int16_t *p, int n, int hz) { uint32_t w = pcmw; int i; (void)a; if (hz != rate) STORE(rate, hz); if (PCMN - (w - LOAD(pcmr)) < (uint32_t)n) return; for (i = 0; i < n; i++) { pcm[(w + (uint32_t)i) % PCMN][0] = p[2 * i]; pcm[(w + (uint32_t)i) % PCMN][1] = p[2 * i + 1]; } STORE(pcmw, w + (uint32_t)n);
  if (!said && A.good > 1) { said = 1; tell("playing %d %x\n", now_khz, (unsigned)now_sid); tell("sound %d %d %d\n", hz, A.p.stereo || A.p.ps, now_kbps); } }
typedef struct { int khz, n; uint16_t eid; uint8_t ecc; char name[17]; struct { uint32_t sid; int kbps; char name[17]; } s[DAB_MAXSVC]; } ens; static ens E[41]; static int ne;
static const int BAND[] = { 174928, 176640, 178352, 180064, 181936, 183648, 185360, 187072, 188928, 190640, 192352, 194064, 195936, 197648, 199360, 201072, 202928, 204640, 206352, 208064, 209936, 211648, 213360, 215072, 216928, 218640, 220352, 222064, 223936, 225648, 227360, 229072, 230784, 232496, 234208, 235776, 237488, 239200 };
static void clean(char *o, const char *i) { int n = 0; for (; *i && n < 16; i++) o[n++] = (unsigned char)*i < 32 || (unsigned char)*i > 126 ? '?' : *i; o[n] = 0; }   /* EBU Latin beyond ASCII: not translated yet */
static void list(void) { int i, k; for (i = 0; i < ne; i++) { tell("ensemble %d %x %x %s\n", E[i].khz, E[i].eid, E[i].ecc, E[i].name); for (k = 0; k < E[i].n; k++) tell("station %d %x %d %s\n", E[i].khz, (unsigned)E[i].s[k].sid, E[i].s[k].kbps, E[i].s[k].name); } }
static int learn(void) {   /* what the current channel says about itself; 1 = something new */
  ens *e = 0; int i, k, fresh = 0; char t[17]; if (!D.has_label || !D.nsvc) return 0; for (i = 0; i < ne; i++) if (E[i].khz == now_khz) e = E + i;
  if (e && e->eid != D.eid) { e->n = 0; e->eid = D.eid; e->name[0] = 0; } if (!e) { if (ne == 41) return 0; e = E + ne++; memset(e, 0, sizeof *e); e->khz = now_khz; e->eid = D.eid; }
  clean(t, D.label); if (strcmp(t, e->name) || e->ecc != D.ecc) { memcpy(e->name, t, 17); e->ecc = D.ecc; fresh = 1; tell("ensemble %d %x %x %s\n", e->khz, e->eid, e->ecc, t); }
  for (i = 0; i < D.nsvc; i++) { dab_svc *s = D.svc + i; int r = D.sub[s->sub].kbps; if (!s->has_label || !s->has_audio || !s->plus || !D.sub[s->sub].used) continue; clean(t, s->label); for (k = 0; k < e->n && e->s[k].sid != s->sid; k++) ;
    if (k == DAB_MAXSVC) continue; if (k < e->n && !strcmp(t, e->s[k].name) && e->s[k].kbps == r) continue; if (k == e->n) e->n++; e->s[k].sid = s->sid; e->s[k].kbps = r; memcpy(e->s[k].name, t, 17); fresh = 1; tell("station %d %x %d %s\n", e->khz, (unsigned)s->sid, r, t); }
  return fresh; }
static uint32_t skip; static void silent(void) { D.sel = -1; STORE(on, 0); STORE(turn, turn + 1); now_sid = 0; said = 0; dab_audio_close(&A); memset(&A, 0, sizeof A); A.pcm = heard; }
static void tune(int khz) { silent(); STORE(now_khz, khz); ask(1, (uint32_t)khz * 1000u); dab_init(&D); D.on_au = dab_audio_frame; D.arg = &A; STORE(iqr, LOAD(iqw)); skip = DAB_FS / 5 * 2; }   /* what is still on its way belongs to the old channel */
static void *work(void *x) { int scan = -1, sel = -1, sync = 0, l_seen = 0; uint32_t fed = 0, quiet = 0, since = 0, ok = 0, okat = 0, bad = 0; (void)x;
  for (;;) { uint32_t r, have, n;
    if (LOAD(o_no) != o_seen) { int w, f; uint32_t s; lock(); w = o_what; f = o_khz; s = o_sid; o_seen = o_no; unlock();
      if (scan >= 0) { scan = -1; tell("scan done\n"); } fed = quiet = 0; sync = 0; ok = okat = 0;
      if (w == O_SCAN) { scan = 0; tell("scan %d\n", BAND[0]); tune(BAND[0]); } else if (w == O_TUNE) tune(f); else if (w == O_STOP) silent();
      else if (w == O_PLAY) { if (f != now_khz || !D.state) tune(f); else silent(); now_sid = s; sel = -1; since = ms(); bad = 0; } }
    if (LOAD(list_no) != l_seen) { l_seen = LOAD(list_no); tell("source %d\n", LOAD(linked)); list(); if (sync) tell("sync 1 %d\n", now_khz); }
    r = iqr; have = LOAD(iqw) - r; if (have < 32768 || !now_khz) { if (!now_khz) STORE(iqr, r + have); usleep(4000); if (now_sid && !said && !bad && ms() - since > 5000) { bad = 1; tell("failed %d %x\n", now_khz, (unsigned)now_sid); } continue; }
    n = IQN - r % IQN; if (n > 32768) n = 32768; if (skip) { if (n > skip) n = skip; skip -= n; STORE(iqr, r + n); continue; }
    dab_feed(&D, iq + r % IQN, n / 2); STORE(iqr, r + n); fed += n / 2;
    if (D.fib_ok != ok) { ok = D.fib_ok; okat = fed; } if (D.has_label && (D.state && fed - okat < DAB_FS) != sync) { sync = !sync; tell("sync %d %d\n", sync, now_khz); }
    if (learn()) quiet = fed;
    if (now_sid && sel) { sel = dab_select(&D, now_sid); if (!sel) { int i; for (i = 0; i < D.nsvc; i++) if (D.svc[i].sid == now_sid) now_kbps = D.sub[D.svc[i].sub].kbps; STORE(pcmr, LOAD(pcmw)); STORE(on, 1); } }
    if (now_sid && !said && !bad && ms() - since > 5000) { bad = 1; tell("failed %d %x\n", now_khz, (unsigned)now_sid); }
    if (scan >= 0 && (ok ? (quiet && fed - quiet > DAB_FS) || fed > 5u * DAB_FS : fed > (D.state ? 3u * DAB_FS / 2 : DAB_FS * 7 / 10))) {   /* nothing there, or nothing new for a second */
      fed = quiet = ok = okat = 0; sync = 0; if (++scan == (int)(sizeof BAND / sizeof *BAND)) { scan = -1; tell("scan done\n"); if (ne) tune(E[0].khz); else now_khz = 0; } else { tell("scan %d\n", BAND[scan]); tune(BAND[scan]); } } }
}
static void obey(char *l) { char *p = strchr(l, ' '), *q = l; int k; if (p) *p++ = 0; k = p ? atoi(p) : 0; if (p) q = strchr(p, ' ');
  if (!strcmp(l, "scan")) order(O_SCAN, 0, 0); else if (!strcmp(l, "tune") && k > 0) order(O_TUNE, k, 0); else if (!strcmp(l, "play") && k > 0 && q) order(O_PLAY, k, (uint32_t)strtoul(q + 1, 0, 16)); else if (!strcmp(l, "stop")) order(O_STOP, 0, 0); else if (!strcmp(l, "mute")) STORE(muted, k != 0); else if (!strcmp(l, "list")) STORE(list_no, list_no + 1); }
int main(int c, char **v) { int port = 5393, l, y = 1, i; pthread_t t; struct sockaddr_in a; char b[256]; signal(SIGPIPE, SIG_IGN); A.pcm = heard;
  for (i = 1; i + 1 < c; i += 2) { if (!strcmp(v[i], "-p")) port = atoi(v[i + 1]); else if (!strcmp(v[i], "-a")) route = v[i + 1]; else if (!strcmp(v[i], "-w")) tofile = v[i + 1]; else if (!strcmp(v[i], "-b")) power = atoi(v[i + 1]) == 1; else if (!strcmp(v[i], "-s") && !memcmp(v[i + 1], "usb", 3)) { usb = 1; if (v[i + 1][3] == ':') usb_path(v[i + 1] + 4); } else if (!strcmp(v[i], "-s")) { char *q = strchr(v[i + 1], ':'); if (q) { *q = 0; s_port = atoi(q + 1); } s_addr_ = ntohl(inet_addr(v[i + 1])); } }
  for (i = 1; i + 1 < c; i += 2) if (!strcmp(v[i], "-o")) obey(v[i + 1]);
  l = socket(AF_INET, SOCK_STREAM, 0); setsockopt(l, SOL_SOCKET, SO_REUSEADDR, &y, sizeof y); addr(&a, 0x7f000001, port); if (l < 0 || bind(l, (void *)&a, sizeof a) || listen(l, 1)) { printf("dabd: port %d is not free\n", port); return 1; }
  if (pthread_create(&t, 0, listen_in, 0) || pthread_create(&t, 0, work, 0) || pthread_create(&t, 0, play, 0)) return 1;
  for (;;) { int s = accept(l, 0, 0), n = 0, k; if (s < 0) { usleep(100000); continue; } lock(); client = s; unlock(); while ((k = (int)recv(s, b + n, sizeof b - 1 - (size_t)n, 0)) > 0) { char *e; n += k; b[n] = 0; while ((e = strchr(b, '\n'))) { *e = 0; if (e > b && e[-1] == '\r') e[-1] = 0; obey(b); n -= (int)(e + 1 - b); memmove(b, e + 1, (size_t)n + 1); } if (n == sizeof b - 1) n = 0; } lock(); client = -1; unlock(); close(s); }
}
