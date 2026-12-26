/* dabair [port] [tones]: pretends to be a USB radio stick shared by rtl_tcp (127.0.0.1 only), with two made-up DAB+ ensembles on the air: channel 8D
 * (201.072 MHz) and 9C (206.352 MHz), three stations each; noise everywhere else. Nothing is radiated. "tones": plain tones in place of little tunes, for measuring. */
#include "tx.h"
#include "enc960.h"
#include <stdio.h>
#include <unistd.h>
#include <pthread.h>
#include <signal.h>
#include <time.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
static tx_t T[2]; static long at[2][TXN]; static volatile uint32_t hz = 100000000; static volatile int fd = -1, alive; static int tones;
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + t.tv_nsec * 1e-9; }
static double tune(void *a, int c, long n, int rate) {   /* a little tune, another one for every station */
  int s = *(int *)a, k; static const int sc[8] = { 0, 2, 4, 7, 9, 12, 14, 16 }; double t = (double)n / rate, len = .22 + .03 * s, v = 0; long i = (long)(t / len);
  for (k = 0; k < 3 && i - k >= 0; k++) { uint32_t r = (uint32_t)(i - k) * 2654435761u + (uint32_t)s * 40503u; double u = t - (double)(i - k) * len, f = 262 * pow(2, (s % 5) / 12.) * pow(2, sc[r >> 13 & 7] / 12.), e = exp(-5 * u) * (1 - exp(-300 * u)); v += e * (sin(2 * M_PI * f * u) + .3 * sin(4 * M_PI * f * u)) * ((r >> 20 & 1) == (uint32_t)c ? .5 : 1); }
  return 8000 * v;
}
static void fill(void *a, int k, uint8_t *b, int n) { int e = (int)(intptr_t)a, s = e * TXN + k; tx_stn *q = T[e].st + k; int core = q->dac48 ? q->sbr ? 24000 : 48000 : q->sbr ? 16000 : 32000; if (tones) { double h[2] = { 500 + 150 * s, 575 + 150 * s }; enc_au(b, n, core, at[e][k]++, h, 12000); } else enc_any(b, n, core, at[e][k]++, tune, &s); }
#ifdef DABAIR_LIB
#define tuned(x) ((void)0)
#else
#define tuned(x) fprintf(stderr, "tuned to %.3f MHz\n", (x) / 1e6)
#endif
static void *hear(void *x) { uint8_t c[5]; int n = 0, k, f = fd; (void)x; while ((k = (int)recv(f, c + n, (size_t)(5 - n), 0)) > 0) { if ((n += k) < 5) continue; n = 0; if (c[0] == 1) { hz = (uint32_t)c[1] << 24 | (uint32_t)c[2] << 16 | (uint32_t)c[3] << 8 | c[4]; tuned(hz); } } alive = 0; return 0; }
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif
#ifdef DABAIR_LIB
#define say(...) ((void)n, (void)busy)
int dabair(int c, char **v) {   /* for the emulator's window: runs in a thread, comes back at once if something else has the port, as a real stick with rtl_tcp */
#else
#define say(...) fprintf(stderr, __VA_ARGS__)
int main(int c, char **v) {
#endif
  static const tx_stn A[TXN] = { { 0x1201, "Digital One", { 1, 0, 3, 0, 0, 48, 64 }, 1, 1 }, { 0x1202, "Digital Two", { 1, 0, 2, 0, 60, 96, 96 }, 1, 0 }, { 0x1203, "Digital Three", { 1, 0, 3, 1, 700, 72, 128 }, 0, 1 } };
  static const tx_stn B[TXN] = { { 0x1301, "Second One", { 1, 0, 3, 0, 0, 48, 64 }, 1, 1 }, { 0x1302, "Second Two", { 1, 0, 2, 0, 60, 96, 96 }, 1, 0 }, { 0x1303, "Second Three", { 1, 0, 3, 0, 300, 96, 128 }, 1, 1 } };
  static const uint32_t F[2] = { 201072000, 206352000 }; tx_chan ch = { 15, 1310, 20, .3, 150, 30 }; static uint8_t b[(DAB_FRAME + 4096) * 2], quiet[DAB_FRAME * 2]; int l, y = 1, i; struct sockaddr_in a; memset(&a, 0, sizeof a);
#ifndef H11_READY
  if (c > 1 && !strcmp(v[1], "--table")) { int j; enc_init(); printf("static const hcode H11[17][17] = {"); for (i = 0; i < 17; i++) for (j = 0; j < 17; j++) printf("%s{%d,%d}%s", j ? "" : "{", H11[i][j].code, H11[i][j].len, j < 16 ? "," : i < 16 ? "},\n" : "}"); printf("};\n"); return 0; }
#endif
  signal(SIGPIPE, SIG_IGN); tones = c > 2; enc_init(); tx_init(&T[0], A, &ch, 4242); tx_init(&T[1], B, &ch, 777); T[1].eid = 0x1002; T[1].ename = "Second ensemble"; for (i = 0; i < 2; i++) { T[i].ecc = 0xe1; T[i].fill = fill; T[i].arg = (void *)(intptr_t)i; }
  for (i = 0; i < DAB_FRAME * 2; i++) { double q = 127.4 + 12 * gauss(&T[0]); quiet[i] = (uint8_t)(q < 0 ? 0 : q > 255 ? 255 : q); }
  l = socket(AF_INET, SOCK_STREAM, 0); setsockopt(l, SOL_SOCKET, SO_REUSEADDR, &y, sizeof y); a.sin_family = AF_INET; a.sin_port = htons((uint16_t)(c > 1 ? atoi(v[1]) : 1234)); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (bind(l, (void *)&a, sizeof a) || listen(l, 1)) { double busy = 0; long n = 0; say("dabair: port in use\n"); close(l); (void)n; (void)busy; return 1; }
  for (;;) { pthread_t t; double due, busy = 0; long n = 0; static const uint8_t hd[12] = { 'R', 'T', 'L', '0', 0, 0, 0, 5, 0, 0, 0, 29 };
    fd = accept(l, 0, 0); if (fd < 0) continue; 
#ifdef SO_NOSIGPIPE
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &y, sizeof y);
#endif
    alive = 1; pthread_create(&t, 0, hear, 0); send(fd, hd, 12, 0); due = now();
    while (alive) { double s = now(); size_t z = sizeof quiet, o = 0; const uint8_t *p = quiet; for (i = 0; i < 2; i++) if (llabs((long long)hz - F[i]) < 100000) { z = tx_iq(&T[i], b, DAB_FRAME + 4096) * 2; p = b; } busy += now() - s; n++;
      while (o < z && alive) { ssize_t k = send(fd, p + o, z - o, MSG_NOSIGNAL); if (k <= 0) { alive = 0; break; } o += (size_t)k; } due += .096; s = now(); if (due > s) usleep((useconds_t)((due - s) * 1e6)); else if (s - due > 1) due = s; }
    shutdown(fd, SHUT_RDWR); pthread_join(t, 0); close(fd); say("receiver gone after %.1f s, %.0f %% of one core\n", n * .096, n ? 100 * busy / (n * .096) : 0); }
}
