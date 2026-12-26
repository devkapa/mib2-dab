/* The few C library calls used on the unit (QNX 6.5 values) */
#ifndef UNIT_H
#define UNIT_H
#include <stddef.h>
int printf(const char *, ...); int open(const char *, int, ...); int close(int); int read(int, void *, unsigned); int atoi(const char *); unsigned long strtoul(const char *, char **, int);
void *memcpy(void *, const void *, size_t); void *memmove(void *, const void *, size_t); void *memset(void *, int, size_t);
void *malloc(size_t); void free(void *); void *calloc(size_t, size_t); int abs(int); int memcmp(const void *, const void *, size_t); void exit(int); int strcmp(const char *, const char *);
typedef unsigned clock_t; clock_t clock(void);
#define CLOCKS_PER_SEC 1000000
#define O_RDONLY 0
#define stderr 0
#ifdef TALK
#define fprintf(f, ...) do { char t_[200]; int n_ = snprintf(t_, sizeof t_, __VA_ARGS__); if (n_ > (int)sizeof t_ - 1) n_ = sizeof t_ - 1; if (write(1, t_, (unsigned)n_) < 0) break; } while (0)   /* the radio stick: straight to the log */
#else
#define fprintf(...) ((void)0)
#endif   /* FAAD2's own complaints; nobody reads them on the unit */
#define qsort unit_qsort
static inline void unit_qsort(void *v, size_t n, size_t z, int (*c)(const void *, const void *)) {   /* a few dozen bytes at most */
  unsigned char *b = v; size_t i, j, k; for (i = 1; i < n; i++) for (j = i; j && c(b + (j - 1) * z, b + j * z) > 0; j--) for (k = 0; k < z; k++) { unsigned char t = b[j * z + k]; b[j * z + k] = b[(j - 1) * z + k]; b[(j - 1) * z + k] = t; } }
/* what dabd needs besides (QNX 6.5 values, as in the CarPlay receiver's plat.h) */
#include <stdint.h>
int usleep(unsigned); unsigned sleep(unsigned); int write(int, const void *, unsigned); int snprintf(char *, size_t, const char *, ...); char *strchr(const char *, int); size_t strlen(const char *);
void *dlopen(const char *, int); void *dlsym(void *, const char *); void (*signal(int, void (*)(int)))(int);
struct timespec { int tv_sec, tv_nsec; }; int clock_gettime(int, struct timespec *); struct timeval { int tv_sec, tv_usec; }; typedef int ssize_t; typedef int pthread_t; int pthread_create(pthread_t *, const void *, void *(*)(void *), void *);
#define EIO 5
#define ENOMEM 12
#define EINVAL 22
#define CLOCK_MONOTONIC 2
#define O_WRONLY 1
#define O_CREAT 0x100
#define O_TRUNC 0x200
#define RTLD_LAZY 1
#define SIGPIPE 13
#define SIG_IGN ((void (*)(int))1)
#define AF_INET 2
#define SOCK_STREAM 1
#define SOL_SOCKET 0xffff
#define SO_REUSEADDR 4
struct in_addr { uint32_t s_addr; }; struct sockaddr_in { uint8_t sin_len, sin_family; uint16_t sin_port; struct in_addr sin_addr; char sin_zero[8]; };
int socket(int, int, int); int bind(int, const void *, unsigned); int listen(int, int); int accept(int, void *, unsigned *); int connect(int, const void *, unsigned); int send(int, const void *, size_t, int); int recv(int, void *, size_t, int); int setsockopt(int, int, int, const void *, unsigned); uint32_t inet_addr(const char *);
#define htonl(x) __builtin_bswap32(x)
#define ntohl(x) __builtin_bswap32(x)
#define htons(x) __builtin_bswap16(x)
#endif
