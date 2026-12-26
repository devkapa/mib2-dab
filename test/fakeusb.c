/* A pretend USB client library (libusbdi) with one pretend stick (RTL2832U + R860) in it, for tests on a computer and in the emulated unit. The stick is plugged in while an
 * rtl_tcp server (test/dabair.c) answers at the address in $STICK or in the file /dev/shmem/stick; its I/Q comes from there. The chip's registers are taken at their word:
 * the server is tuned to what the tuner's PLL and the RTL2832U's mixer are really set to. A call the real library or chip would not accept ends the program with a message.
 * $STICK_BAD = n: every n-th buffer fails. $STICK_HANG = n: after n buffers nothing comes until the FIFO is reset, once. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
char *getenv(const char *);
typedef struct { uint32_t vendor, device, dclass, subclass, protocol; } ident_t;
typedef struct { uint8_t path, devno; uint16_t generation; ident_t ident; uint32_t config, iface, alternate; } inst_t;
typedef struct { uint32_t nentries; void (*ins)(void *, inst_t *), (*rem)(void *, inst_t *); void *event; } funcs_t;
typedef struct { const char *path; uint16_t vusb, vusbd; uint32_t flags; int argc; char **argv; uint32_t evtbufsz; ident_t *ident; funcs_t *funcs; uint16_t wait; uint8_t prio; } parm_t;
typedef struct urb { struct urb *next; int kind, in, live; uint8_t *buf; uint32_t len, req, type, val, idx, status, got; void (*func)(void *, void *, void *); void *arg, *pipe; } urb_t;
typedef struct { int devno, iface, chosen; } dev_t_; typedef struct { dev_t_ *dev; int ep; } pipe_t_;
static parm_t P; static int there, devno, conf, sock = -1, run, up = 1; static urb_t *q; static volatile int busy; static uint8_t demod[16][256], usbb[0x3000], sysb[0x3100], tun[64]; static int ptr; static uint32_t sent; static void *mem[64]; static size_t memn[64];
static void lock(void) { while (__atomic_exchange_n(&busy, 1, __ATOMIC_ACQUIRE)) usleep(200); } static void unlock(void) { __atomic_store_n(&busy, 0, __ATOMIC_RELEASE); }
#define say(...) do { char b_[200]; int n_ = snprintf(b_, sizeof b_, __VA_ARGS__); if (write(1, b_, (unsigned)n_) < 0) break; } while (0)
#define must(x) do { if (!(x)) { say("fakeusb: WRONG CALL, line %d: %s\n", __LINE__, #x); exit(99); } } while (0)
#define ABORTED 0x08000000u
#define GOOD 0x01000000u
#define BAD 0x0200000fu
static uint8_t rev(uint8_t b) { int i; uint8_t r = 0; for (i = 0; i < 8; i++) r |= (uint8_t)((b >> i & 1) << (7 - i)); return r; }
static void order(uint8_t c, uint32_t v) { uint8_t b[5] = { c, (uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v }; if (sock >= 0) send(sock, b, 5, 0); }
static void tuned(void) {   /* where the stick really listens now */
  double x = 28.8e6, n = 4 * (tun[0x14] & 63) + (tun[0x14] >> 6) + 13 + (tun[0x12] & 8 ? 0 : (tun[0x16] << 8 | tun[0x15]) / 65536.), lo = 2 * x * n / (2 << (tun[0x10] >> 5)); int f = (demod[1][0x19] & 63) << 16 | demod[1][0x1a] << 8 | demod[1][0x1b]; double rf = lo - ((-f) & 0x3fffff) * x / 4194304.; uint32_t hz = (uint32_t)(rf + .5), near;
  if (!run || rf < 160e6 || rf > 250e6 || hz == sent) return; near = (hz + 8000) / 16000 * 16000; must(hz + 400 > near && near + 400 > hz); /* DAB channels lie on multiples of 16 kHz */ sent = hz; order(1, hz); say("fakeusb: tuned to %u Hz, off by %d\n", (unsigned)hz, (int)(hz - near)); }
static int control(urb_t *u) {   /* the chip; 0 = it does not answer */
  uint8_t *b = u->buf; uint32_t blk = u->idx >> 8, i; static const char *const S[] = { "RTLSDRBlog", "Blog V3", "00000001" };
  if (!(u->type & 0x60)) { must(u->type == 0);
    if (u->req == 8) { b[0] = (uint8_t)conf; u->got = 1; return 1; } must(u->req == 6 && u->in);
    if (u->val == 0x100) { static const uint8_t d[18] = { 18, 1, 0, 2, 0, 0, 0, 64, 0xda, 0x0b, 0x38, 0x28, 0, 1, 1, 2, 3, 1 }; must(u->len >= 18); memcpy(b, d, 18); u->got = 18; return 1; }
    if (u->val == 0x200) { static const uint8_t d[34] = { 9, 2, 34, 0, 2, 1, 4, 0x80, 250, 9, 4, 0, 0, 1, 255, 255, 255, 5, 7, 5, 0x81, 2, 0, 2, 0, 9, 4, 1, 0, 0, 255, 255, 255, 5 }; must(u->len >= 34); memcpy(b, d, 34); u->got = 34; return 1; }
    if (u->val == 0x300) { must(u->len >= 4); b[0] = 4; b[1] = 3; b[2] = 9; b[3] = 4; u->got = 4; return 1; }
    if (u->val > 0x300 && u->val < 0x304 && u->idx == 0x409) { const char *s = S[u->val - 0x301]; b[0] = (uint8_t)(2 + 2 * strlen(s)); b[1] = 3; for (i = 0; s[i]; i++) { b[2 + 2 * i] = (uint8_t)s[i]; b[3 + 2 * i] = 0; } u->got = b[0]; return 1; } return 0; }
  must(u->type == 0x40 && u->req == 0 && conf == 1); must(u->len >= 1 && u->len <= 8); must(u->in == !(u->idx & 0x10)); u->got = u->len;
  if (blk == 6) { if (demod[1][1] != 0x18) return 0; if (u->val != 0x34) return 0;   /* the way to the tuner is open, and it is an R860 */
    if (u->in) { for (i = 0; i < u->len; i++) { static const uint8_t r[5] = { 0x96, 0, 0x40, 0, 0x28 }; uint32_t a = i; b[i] = rev(a < 5 ? r[a] : tun[a & 31]); } return 1; }
    ptr = b[0]; for (i = 1; i < u->len; i++) { must(ptr >= 5 && ptr < 35);   /* librtlsdr also writes three zeros behind the last register (31) */ tun[ptr++] = b[i]; } return 1; }
  if (blk == 0) { uint32_t pg = u->idx & 15, a = u->val >> 8; must((u->val & 0xff) == 0x20 && u->len <= 2); for (i = 0; i < u->len; i++) { if (u->in) b[i] = demod[pg][(a + i) & 255]; else demod[pg][(a + i) & 255] = b[i]; }
    if (!u->in && pg == 1 && a == 1 && b[0] == 0x10) tuned(); if (!u->in && pg == 1 && a <= 0x1b && a >= 0x19 && demod[1][1] == 0x10) tuned(); return 1; }
  if (blk == 1) { must(u->val >= 0x2000 && u->val < 0x2ff0); for (i = 0; i < u->len; i++) { if (u->in) b[i] = usbb[u->val + i]; else usbb[u->val + i] = b[i]; } if (!u->in && u->val == 0x2148) { run = !(b[0] & 0x10); if (!run) up = 1; } return 1; }
  must(blk == 2 && u->val >= 0x3000 && u->val < 0x30f0); for (i = 0; i < u->len; i++) { if (u->in) b[i] = sysb[u->val + i]; else sysb[u->val + i] = b[i]; } return 1; }
static void finish(urb_t *u, uint32_t st, uint32_t n) { u->status = st; u->got = n; u->live = 0; if (u->func) u->func(u, u->pipe, u->arg); }
static void flush(uint32_t st) { for (;;) { urb_t *u; lock(); if ((u = q)) q = u->next; unlock(); if (!u) return; finish(u, st, 0); } }
static int whole(uint8_t *b, uint32_t n) { uint32_t k = 0; int r; while (k < n) { r = (int)recv(sock, b + k, n - k, 0); if (r <= 0) return -1; k += (uint32_t)r; } return 0; }
static void *stick(void *x) { char a[64]; const char *e = getenv("STICK"); long n = 0; int bad = getenv("STICK_BAD") ? atoi(getenv("STICK_BAD")) : 0, hang = getenv("STICK_HANG") ? atoi(getenv("STICK_HANG")) : 0; (void)x;
  for (;;) { struct sockaddr_in s; inst_t in; char *c; int k, f; uint8_t waste[16384]; memset(a, 0, sizeof a); if (e) snprintf(a, sizeof a, "%s", e); else if ((f = open("/dev/shmem/stick", O_RDONLY)) >= 0) { k = (int)read(f, a, sizeof a - 1); close(f); if (k < 1) a[0] = 0; }
    if (!(c = strchr(a, ':'))) { sleep(1); continue; } *c++ = 0; memset(&s, 0, sizeof s);
#ifndef __linux__
    s.sin_len = sizeof s;
#endif
    s.sin_family = AF_INET; s.sin_port = htons((uint16_t)atoi(c)); s.sin_addr.s_addr = inet_addr(a); sock = socket(AF_INET, SOCK_STREAM, 0);
    if (connect(sock, (void *)&s, sizeof s) || whole(waste, 12)) { close(sock); sock = -1; sleep(1); continue; }
    memset(demod, 0, sizeof demod); memset(tun, 0, sizeof tun); conf = run = 0; sent = 0; memset(&in, 0, sizeof in); in.path = 0; in.devno = (uint8_t)++devno; in.generation = 7; in.ident.vendor = 0x0bda; in.ident.device = 0x2838; there = 1; P.funcs->ins(&P, &in);
    for (;;) { urb_t *u; int ok = 1; lock(); u = run && up ? q : 0; if (u) q = u->next; unlock();
      if (u) { double r = demod[1][0x9f] << 24 | demod[1][0xa0] << 16 | demod[1][0xa1] << 8 | demod[1][0xa2]; r = 28.8e6 * 4194304. / r; must(r > 2047900 && r < 2048100); ok = !whole(u->buf, u->len); if (!ok) { finish(u, ABORTED | 5, 0); break; } n++; if (hang && n == hang) { up = 0; say("fakeusb: goes silent\n"); } if (bad && n % bad == 0) finish(u, BAD, 0); else finish(u, GOOD, u->len); }
      else if (whole(waste, 4096)) break; }
    there = 0; flush(ABORTED | 5); P.funcs->rem(&P, &in); close(sock); sock = -1; sleep(1); } return 0; }
int usbd_connect(parm_t *p, void **c) { static int on; pthread_t t; must(p->path && !strcmp(p->path, "/dev/io-usb/otg") && p->vusb == 0x110 && p->vusbd == 0x101 && p->ident && p->ident->vendor == 0xffffffff && p->funcs && p->funcs->nentries == 3); P = *p; *c = &P; if (!on) { on = 1; pthread_create(&t, 0, stick, 0); } return 0; }
int usbd_disconnect(void *c) { must(c == &P && !there); return 0; }
int usbd_attach(void *c, inst_t *i, size_t x, void **d) { dev_t_ *v; must(c == &P && !x); if (!there || i->devno != devno) return 19; must(i->ident.vendor == 0xffffffff && (i->iface == 0xffffffff || (i->iface == 0 && conf == 1))); v = calloc(1, sizeof *v); v->devno = i->devno; v->iface = (int)i->iface; *d = v; return 0; }
int usbd_detach(void *d) { free(d); return 0; }
int usbd_select_config(void *d, uint8_t c) { must(d && c == 1); conf = c; return 0; }
int usbd_select_interface(void *d, uint8_t i, uint8_t a) { must(((dev_t_ *)d)->iface == 0 && i == 0 && a == 0); ((dev_t_ *)d)->chosen = 1; return there ? 0 : 5; }
int usbd_open_pipe(void *d, const uint8_t *e, void **p) { pipe_t_ *n = calloc(1, sizeof *n); must(e[1] == 1 || e[1] == 5); n->dev = d; if (e[1] == 5) { must(((dev_t_ *)d)->chosen && e[0] == 7 && e[2] == 0x81 && e[3] == 2 && (e[4] | e[5] << 8) == 512); n->ep = 0x81; } *p = n; return 0; }
int usbd_close_pipe(void *p) { must(!((pipe_t_ *)p)->ep || !q); free(p); return 0; }
int usbd_abort_pipe(void *p) { must(((pipe_t_ *)p)->ep == 0x81); flush(ABORTED); return 0; }
int usbd_reset_pipe(void *p) { (void)p; return 0; }
int usbd_reset_device(void *d) { (void)d; return 0; }
void *usbd_alloc(size_t n) { int i; void *m = malloc(n); lock(); for (i = 0; i < 64; i++) if (!mem[i]) { mem[i] = m; memn[i] = n; break; } unlock(); must(i < 64); return m; }
int usbd_free(void *m) { int i; lock(); for (i = 0; i < 64; i++) if (mem[i] == m) { mem[i] = 0; break; } unlock(); must(i < 64); free(m); return 0; }
static void ours(void *m, uint32_t n) { int i; lock(); for (i = 0; i < 64; i++) if (mem[i] == m && memn[i] >= n) break; unlock(); must(i < 64); }
void *usbd_alloc_urb(void *l) { must(!l); return calloc(1, sizeof(urb_t)); }
void *usbd_free_urb(void *u) { must(!((urb_t *)u)->live); free(u); return 0; }
int usbd_setup_bulk(void *v, uint32_t f, void *a, uint32_t n) { urb_t *u = v; must(!u->live && f == 5 && n % 512 == 0 && n); ours(a, n); u->kind = 3; u->in = 1; u->buf = a; u->len = n; return 0; }
int usbd_setup_vendor(void *v, uint32_t f, uint16_t r, uint16_t t, uint16_t val, uint16_t idx, void *a, uint32_t n) { urb_t *u = v; must(!u->live && (f == 5 || f == 2)); ours(a, n); u->kind = 1; u->in = f & 1; u->req = r; u->type = t; u->val = val; u->idx = idx; u->buf = a; u->len = n; return 0; }
int usbd_io(void *v, void *p, void (*f)(void *, void *, void *), void *arg, uint32_t t) { urb_t *u = v, **e; pipe_t_ *pp = p; must(t); u->pipe = p; u->func = f; u->arg = arg; u->status = 0; u->got = 0; if (!there || pp->dev->devno != devno) return 19;
  if (!pp->ep) { must(u->kind == 1 && !f); usleep(300); if (!control(u)) { u->status = 0x02000004; u->got = 0; return 5; } u->status = GOOD; return 0; }
  must(u->kind == 3 && f && t == 0xffffffff); lock(); u->live = 1; u->next = 0; for (e = &q; *e; e = &(*e)->next) { }
  *e = u; unlock(); return 0; }
int usbd_urb_status(void *v, uint32_t *s, uint32_t *n) { urb_t *u = v; if (s) *s = u->status; if (n) *n = u->got; return u->status == GOOD ? 0 : 5; }
