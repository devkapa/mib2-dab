/* AAC frames of a DAB+ station -> 16-bit stereo sound at 48 or 32 kHz. Decoding is FAAD2 (GPL); a lost frame becomes silence of the same length. */
#ifndef DABAUDIO_H
#define DABAUDIO_H
#include "dab.h"
typedef struct { void *h; dab_aac p; int open, rate; uint32_t good, bad; void (*pcm)(void *, const int16_t *, int frames, int rate); void *arg; } dab_audio;
void dab_audio_frame(void *dab_audio_, const dab_aac *, const uint8_t *, int);   /* fits dab_t.on_au; arg = a zeroed dab_audio with pcm set */
void dab_audio_close(dab_audio *);
#endif
