/* The libusb calls librtlsdr makes, on top of the unit's own USB client library (libusbdi.so.2, QNX 6.5). The unit also has a libusb-1.0, but that one only looks at
 * the inner USB host (/dev/io-usb/io-usb); the socket in the console hangs on /dev/io-usb/otg. Argument order and structures were read off the unit's library and
 * its users. libusbdi reports insertions and finished transfers from a thread of its own; here they are only noted there, and handed on in libusb_handle_events...,
 * as librtlsdr expects. One stick, one interface, one bulk pipe. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <dlfcn.h>
#include "libusb.h"
#ifndef USBDI
#define USBDI "libusbdi.so.2"
#endif
typedef struct { uint32_t vendor, device, dclass, subclass, protocol; } ident_t;
typedef struct { uint8_t path, devno; uint16_t generation; ident_t ident; uint32_t config, iface, alternate; } inst_t;
typedef struct { uint32_t nentries; void (*insertion)(void *, inst_t *), (*removal)(void *, inst_t *), (*event)(void *, inst_t *, uint16_t); } funcs_t;
typedef struct { const char *path; uint16_t vusb, vusbd; uint32_t flags; int argc; char **argv; uint32_t evtbufsz; ident_t *ident; funcs_t *funcs; uint16_t connect_wait; uint8_t prio; } parm_t;
enum { DIR_IN = 1, DIR_OUT = 2, SHORT_OK = 4 };
#define FOREVER 0xffffffffu
static struct { void *lib; int (*connect)(parm_t *, void **), (*disconnect)(void *), (*attach)(void *, inst_t *, size_t, void **), (*detach)(void *), (*select_config)(void *, uint8_t), (*select_interface)(void *, uint8_t, uint8_t),
  (*open_pipe)(void *, const void *, void **), (*close_pipe)(void *), (*abort_pipe)(void *), (*reset_pipe)(void *), (*reset_device)(void *), (*free_)(void *), (*setup_bulk)(void *, uint32_t, void *, uint32_t),
  (*setup_vendor)(void *, uint32_t, uint16_t, uint16_t, uint16_t, uint16_t, void *, uint32_t), (*io)(void *, void *, void (*)(void *, void *, void *), void *, uint32_t), (*urb_status)(void *, uint32_t *, uint32_t *); void *(*alloc)(size_t), *(*alloc_urb)(void *), *(*free_urb)(void *); } U;
struct libusb_device { int there, refs; inst_t at; struct libusb_device_descriptor d; };
struct libusb_device_handle { libusb_device *dev; void *ctl, *ctlpipe, *ifc, *bulk; };
enum { IDLE, FLYING, DONE };
typedef struct xfer { struct xfer *next; void *urb; uint8_t *mem; int size, state, cancel, lost; uint32_t since, no; struct libusb_transfer t; } xfer_t;
static struct libusb_device devs[8]; static void *conn; static uint32_t alone; static const char *where = "/dev/io-usb/otg"; static xfer_t *all; static int busy; static uint32_t landings;
static void lock(void) { while (__atomic_exchange_n(&busy, 1, __ATOMIC_ACQUIRE)) usleep(500); } static void unlock(void) { __atomic_store_n(&busy, 0, __ATOMIC_RELEASE); }
static uint32_t ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint32_t)t.tv_sec * 1000u + (uint32_t)t.tv_nsec / 1000000u; }
void usb_path(const char *p) { where = p; }

/* ---- what is plugged in; called by the library's own thread */
static void plugged(void *c, inst_t *i) { int k; (void)c; lock(); for (k = 0; k < 8; k++) if (!devs[k].there && !devs[k].refs) { memset(&devs[k], 0, sizeof devs[k]); devs[k].there = 1; devs[k].at = *i; devs[k].d.idVendor = (uint16_t)i->ident.vendor; devs[k].d.idProduct = (uint16_t)i->ident.device; break; } unlock(); }
static void pulled(void *c, inst_t *i) { int k; (void)c; lock(); for (k = 0; k < 8; k++) if (devs[k].there && devs[k].at.path == i->path && devs[k].at.devno == i->devno) devs[k].there = 0; unlock(); }
static int load(void) {
  if (U.lib) return 0; if (!(U.lib = dlopen(USBDI, RTLD_LAZY))) return -1;
#define GET(f, n) if (!(*(void **)&U.f = dlsym(U.lib, "usbd_" n))) { U.lib = 0; return -1; }
  GET(connect, "connect") GET(disconnect, "disconnect") GET(attach, "attach") GET(detach, "detach") GET(select_config, "select_config") GET(select_interface, "select_interface") GET(open_pipe, "open_pipe") GET(close_pipe, "close_pipe") GET(abort_pipe, "abort_pipe") GET(reset_pipe, "reset_pipe")
  GET(reset_device, "reset_device") GET(free_, "free") GET(setup_bulk, "setup_bulk") GET(setup_vendor, "setup_vendor") GET(io, "io") GET(urb_status, "urb_status") GET(alloc, "alloc") GET(alloc_urb, "alloc_urb") GET(free_urb, "free_urb") return 0; }
int libusb_init(libusb_context **c) { static ident_t any; static funcs_t f = { 3, plugged, pulled, 0 }; parm_t p; int k, used = 0;
  if (c) *c = (void *)&all; if (load()) return LIBUSB_ERROR_NOT_FOUND;
  lock(); for (k = 0; k < 8; k++) used |= devs[k].there | devs[k].refs; unlock();
  if (used) alone = ms(); else if (conn && ms() - alone > 10000) { void *o = conn; conn = 0; U.disconnect(o); }   /* the unit restarts this USB host when CarPlay swaps roles: an old connection would stay deaf */
  if (conn) return 0;
  memset(&any, 255, sizeof any); memset(&p, 0, sizeof p); p.path = where; p.vusb = 0x110; p.vusbd = 0x101; p.ident = &any; p.funcs = &f; alone = ms(); if (U.connect(&p, &conn)) { conn = 0; return LIBUSB_ERROR_NOT_FOUND; }
  usleep(300000); return 0; }   /* what is already plugged in is reported now */
void libusb_exit(libusb_context *c) { (void)c; }
ssize_t libusb_get_device_list(libusb_context *c, libusb_device ***l) { int k, n = 0; (void)c; if (!(*l = calloc(9, sizeof **l))) return LIBUSB_ERROR_NO_MEM; lock(); for (k = 0; k < 8; k++) if (devs[k].there) { devs[k].refs++; (*l)[n++] = &devs[k]; } unlock(); return n; }
void libusb_free_device_list(libusb_device **l, int unref) { int k; if (!l) return; lock(); for (k = 0; unref && l[k]; k++) l[k]->refs--; unlock(); free(l); }
int libusb_get_device_descriptor(libusb_device *d, struct libusb_device_descriptor *o) { *o = d->d; return 0; }
libusb_device *libusb_get_device(libusb_device_handle *h) { return h->dev; }

/* ---- control transfers: the caller waits */
int libusb_control_transfer(libusb_device_handle *h, uint8_t type, uint8_t req, uint16_t val, uint16_t idx, unsigned char *b, uint16_t n, unsigned timeout) {
  void *u, *m; uint32_t st = 0, len = 0; int r = LIBUSB_ERROR_NO_MEM, in = type & 0x80; if (!h->dev->there) return LIBUSB_ERROR_NO_DEVICE;
  u = U.alloc_urb(0); m = U.alloc(n ? n : 1);
  if (u && m) { if (!in && n) memcpy(m, b, n); r = LIBUSB_ERROR_IO;
    if (!U.setup_vendor(u, in ? DIR_IN | SHORT_OK : DIR_OUT, req, type & 0x7f, val, idx, m, n) && !U.io(u, h->ctlpipe, 0, 0, timeout ? timeout : FOREVER)) { U.urb_status(u, &st, &len); if (st >> 24 == 1) { if (len > n) len = n; if (in) memcpy(b, m, len); r = in ? (int)len : n; } } }
  if (u) U.free_urb(u); if (m) U.free_(m); return r; }
int libusb_get_string_descriptor_ascii(libusb_device_handle *h, uint8_t i, unsigned char *o, int n) { uint8_t b[255]; int r, lang, k, z = 0; if (!i || n < 1) return LIBUSB_ERROR_INVALID_PARAM;
  r = libusb_control_transfer(h, 0x80, 6, 0x300, 0, b, sizeof b, 1000); if (r < 4) return LIBUSB_ERROR_IO; lang = b[2] | b[3] << 8; r = libusb_control_transfer(h, 0x80, 6, (uint16_t)(0x300 | i), (uint16_t)lang, b, sizeof b, 1000);
  if (r < 2 || b[1] != 3) return LIBUSB_ERROR_IO; if (r > b[0]) r = b[0]; for (k = 2; k + 1 < r && z < n - 1; k += 2) o[z++] = b[k + 1] ? '?' : b[k]; o[z] = 0; return z; }

/* ---- the device */
void libusb_close(libusb_device_handle *h) { if (!h) return; libusb_release_interface(h, 0); if (h->ctlpipe) U.close_pipe(h->ctlpipe); if (h->ctl) U.detach(h->ctl); lock(); h->dev->refs--; unlock(); free(h); }
int libusb_open(libusb_device *d, libusb_device_handle **o) { libusb_device_handle *h = calloc(1, sizeof *h); inst_t i; uint8_t c[18] = { 18, 1, 0, 2, 0, 0, 0, 64 }; if (!h) return LIBUSB_ERROR_NO_MEM; lock(); d->refs++; unlock(); h->dev = d; memset(&i, 255, sizeof i); i.path = d->at.path; i.devno = d->at.devno;
  if (U.attach(conn, &i, 0, &h->ctl)) { h->ctl = 0; libusb_close(h); return LIBUSB_ERROR_ACCESS; } if (U.open_pipe(h->ctl, c, &h->ctlpipe)) { h->ctlpipe = 0; libusb_close(h); return LIBUSB_ERROR_IO; }
  if (libusb_control_transfer(h, 0x80, 6, 0x100, 0, c, 18, 1000) == 18) { d->d.bcdDevice = (uint16_t)(c[12] | c[13] << 8); d->d.iManufacturer = c[14]; d->d.iProduct = c[15]; d->d.iSerialNumber = c[16]; }
  *o = h; return 0; }
int libusb_kernel_driver_active(libusb_device_handle *h, int i) { (void)h; (void)i; return 0; }
int libusb_reset_device(libusb_device_handle *h) { return U.reset_device(h->ctl) ? LIBUSB_ERROR_IO : 0; }
int libusb_claim_interface(libusb_device_handle *h, int n) { uint8_t c[255], ep[7] = { 7, 5, 0x81, 2, 0, 2, 0 }; int r, k; inst_t i;
  r = libusb_control_transfer(h, 0x80, 8, 0, 0, c, 1, 1000); if (r != 1) return LIBUSB_ERROR_IO; if (!c[0] && U.select_config(h->ctl, 1)) return LIBUSB_ERROR_IO;   /* nobody set the stick up yet */
  r = libusb_control_transfer(h, 0x80, 6, 0x200, 0, c, sizeof c, 1000); for (k = 0; k + 6 < r && c[k] > 1; k += c[k]) if (c[k + 1] == 5 && c[k + 2] == 0x81) { memcpy(ep, c + k, 7); break; }
  memset(&i, 255, sizeof i); i.path = h->dev->at.path; i.devno = h->dev->at.devno; i.iface = (uint32_t)n; if (U.attach(conn, &i, 0, &h->ifc)) { h->ifc = 0; return LIBUSB_ERROR_BUSY; }
  if (U.select_interface(h->ifc, (uint8_t)n, 0) || U.open_pipe(h->ifc, ep, &h->bulk)) { h->bulk = 0; libusb_release_interface(h, n); return LIBUSB_ERROR_IO; } return 0; }
int libusb_release_interface(libusb_device_handle *h, int n) { (void)n; if (h->bulk) U.close_pipe(h->bulk); h->bulk = 0; if (h->ifc) U.detach(h->ifc); h->ifc = 0; return 0; }

/* ---- the stream */
#define OF(p) ((xfer_t *)(void *)((char *)(p) - offsetof(xfer_t, t)))
static void landed(void *urb, void *pipe, void *arg) { xfer_t *x = arg; uint32_t st = 0, n = 0; (void)pipe; U.urb_status(urb, &st, &n); lock(); if (x->state == FLYING) {   /* given up already: leave it alone */
    if (n > (uint32_t)x->t.length) n = (uint32_t)x->t.length; x->t.actual_length = (int)n; x->t.status = st >> 24 == 1 ? LIBUSB_TRANSFER_COMPLETED : x->cancel ? LIBUSB_TRANSFER_CANCELLED : st >> 24 == 4 ? LIBUSB_TRANSFER_TIMED_OUT : LIBUSB_TRANSFER_ERROR; x->no = landings++; x->state = DONE; } unlock(); }
struct libusb_transfer *libusb_alloc_transfer(int iso) { xfer_t *x = calloc(1, sizeof *x), **p; (void)iso; if (!x) return 0; lock(); for (p = &all; *p; p = &(*p)->next) { }
  *p = x; unlock(); return &x->t; }
int libusb_submit_transfer(struct libusb_transfer *t) { xfer_t *x = OF(t); int r; if (!t->dev_handle->dev->there) { return LIBUSB_ERROR_NO_DEVICE; } if (x->lost || x->state == FLYING) return LIBUSB_ERROR_BUSY;
  if (!x->urb && !(x->urb = U.alloc_urb(0))) return LIBUSB_ERROR_NO_MEM; if (x->size < t->length) { if (x->mem) U.free_(x->mem); x->size = 0; if (!(x->mem = U.alloc((size_t)t->length))) return LIBUSB_ERROR_NO_MEM; x->size = t->length; }
  x->cancel = 0; x->state = FLYING; r = U.setup_bulk(x->urb, DIR_IN | SHORT_OK, x->mem, (uint32_t)t->length); if (!r) r = U.io(x->urb, t->dev_handle->bulk, landed, x, t->timeout ? t->timeout : FOREVER); if (r) { x->state = IDLE; return LIBUSB_ERROR_IO; } return 0; }
int libusb_cancel_transfer(struct libusb_transfer *t) { xfer_t *x = OF(t); int go; lock(); go = x->state == FLYING; if (go && !x->cancel) { x->cancel = 1; x->since = ms(); } unlock(); if (!go) return LIBUSB_ERROR_NOT_FOUND; U.abort_pipe(t->dev_handle->bulk); return 0; }
int libusb_handle_events_timeout_completed(libusb_context *c, struct timeval *tv, int *stop) { uint32_t t0 = ms(), t = (uint32_t)tv->tv_sec * 1000u + (uint32_t)tv->tv_usec / 1000u; int any = 0; static int faults; (void)c;
  for (;;) { xfer_t *x, *best = 0; lock(); for (x = all; x; x = x->next) { if (x->state == FLYING && x->cancel && ms() - x->since > 1000) { x->no = landings++; x->state = DONE; x->lost = 1; x->t.status = LIBUSB_TRANSFER_CANCELLED; }   /* the abort never came back */
      if (x->state == DONE && (!best || (int32_t)(x->no - best->no) < 0)) best = x; } if (best) best->state = IDLE; unlock();
    /* librtlsdr would give up a buffer for good after one fault; it goes back into the queue here, unless nothing but faults arrives */
    if (best && best->t.status == LIBUSB_TRANSFER_COMPLETED) faults = 0; if (best && best->t.status == LIBUSB_TRANSFER_ERROR && !best->cancel && ++faults < 6) { U.reset_pipe(best->t.dev_handle->bulk); if (!libusb_submit_transfer(&best->t)) { any = 1; continue; } }
    if (best) { any = 1; if (best->t.status == LIBUSB_TRANSFER_COMPLETED) memcpy(best->t.buffer, best->mem, (size_t)best->t.actual_length); best->t.callback(&best->t); continue; }
    if (any || (stop && *stop) || ms() - t0 >= t) return 0; usleep(2000); } }
void libusb_free_transfer(struct libusb_transfer *t) { xfer_t *x, **p; int k; if (!t) return; x = OF(t); if (x->state == FLYING) { libusb_cancel_transfer(t); for (k = 0; k < 500 && __atomic_load_n(&x->state, __ATOMIC_ACQUIRE) == FLYING; k++) usleep(2000); }
  lock(); if (x->state == FLYING) x->lost = 1; x->state = IDLE; for (p = &all; *p; p = &(*p)->next) if (*p == x) { *p = x->next; break; } unlock();
  if (x->lost) return;   /* the USB server may still write into it: better lost than reused */
  if (x->urb) U.free_urb(x->urb); if (x->mem) U.free_(x->mem); free(x); }
static void woke(struct libusb_transfer *t) { *(int *)t->user_data = 1; }
int libusb_bulk_transfer(libusb_device_handle *h, unsigned char ep, unsigned char *b, int n, int *got, unsigned timeout) { int done = 0, r; struct timeval tv = { 1, 0 }; struct libusb_transfer *t = libusb_alloc_transfer(0); if (!t) return LIBUSB_ERROR_NO_MEM;
  libusb_fill_bulk_transfer(t, h, ep, b, n, woke, &done, timeout); r = libusb_submit_transfer(t); if (!r) { while (!done) libusb_handle_events_timeout_completed(0, &tv, &done); if (got) *got = t->actual_length; r = t->status == LIBUSB_TRANSFER_COMPLETED ? 0 : t->status == LIBUSB_TRANSFER_TIMED_OUT ? LIBUSB_ERROR_TIMEOUT : LIBUSB_ERROR_IO; } libusb_free_transfer(t); return r; }
