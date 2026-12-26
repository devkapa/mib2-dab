#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <pthread.h>
#include "rtl-sdr.h"
#include "stick.h"
static rtlsdr_dev_t *rtl; static uint32_t last; static int held; static void (*take)(const uint8_t *, uint32_t);
static void hold(void) { while (__atomic_exchange_n(&held, 1, __ATOMIC_ACQUIRE)) usleep(1000); } static void release(void) { __atomic_store_n(&held, 0, __ATOMIC_RELEASE); }
static uint32_t ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint32_t)t.tv_sec * 1000u + (uint32_t)t.tv_nsec / 1000000u; }
static void heard(unsigned char *b, uint32_t n, void *x) { (void)x; __atomic_store_n(&last, ms(), __ATOMIC_RELEASE); take(b, n); }
static void *watch(void *x) { (void)x; for (;;) { sleep(1); hold(); if (rtl && ms() - __atomic_load_n(&last, __ATOMIC_ACQUIRE) > 3000) { fprintf(stderr, "stick: silent, starting it again\n"); __atomic_store_n(&last, ms(), __ATOMIC_RELEASE); rtlsdr_cancel_async(rtl); } release(); } return 0; }
void stick_tune(uint32_t hz) { hold(); if (rtl && rtlsdr_set_center_freq(rtl, hz)) { usleep(20000); if (rtlsdr_set_center_freq(rtl, hz)) fprintf(stderr, "stick: does not tune to %u\n", (unsigned)hz); } release(); }
int stick_run(int hz, int power, void (*got)(const uint8_t *, uint32_t), void (*up)(void)) { static int watching; rtlsdr_dev_t *d = 0; pthread_t t; int k; take = got;
  if (!watching) watching = !pthread_create(&t, 0, watch, 0);
  if (!rtlsdr_get_device_count() || rtlsdr_open(&d, 0)) return 0;
  k = rtlsdr_get_tuner_type(d); fprintf(stderr, "stick: tuner type %d\n", k); if (k == RTLSDR_TUNER_UNKNOWN || rtlsdr_set_sample_rate(d, (uint32_t)hz)) { rtlsdr_close(d); return 0; }
  rtlsdr_set_tuner_gain_mode(d, 0); rtlsdr_set_agc_mode(d, 1); rtlsdr_set_bias_tee(d, power); rtlsdr_reset_buffer(d);
  hold(); last = ms(); rtl = d; release(); up(); k = rtlsdr_read_async(d, heard, 0, 16, 32768);   /* 16 x 8 ms */
  hold(); rtl = 0; release(); fprintf(stderr, "stick: stopped (%d)\n", k); rtlsdr_close(d); return 1; }
