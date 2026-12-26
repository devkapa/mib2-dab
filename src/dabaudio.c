#include "dabaudio.h"
#include <string.h>
#include "neaacdec.h"
void dab_audio_close(dab_audio *a) { if (a->h) NeAACDecClose(a->h); a->h = 0; a->open = 0; }
static int start(dab_audio *a, const dab_aac *p) {   /* the stream has no headers of its own: the superframe's flags become the decoder's description */
  uint8_t c[7]; int n = 2, core = p->dac48 ? p->sbr ? 6 : 3 : p->sbr ? 8 : 5; unsigned long rate; unsigned char ch; NeAACDecConfigurationPtr q;
  dab_audio_close(a); a->p = *p; a->rate = p->dac48 ? 48000 : 32000; if (!(a->h = NeAACDecOpen())) return -1;
  q = NeAACDecGetCurrentConfiguration(a->h); q->outputFormat = FAAD_FMT_16BIT; q->downMatrix = 1; q->dontUpSampleImplicitSBR = 0; NeAACDecSetConfiguration(a->h, q);
  c[0] = (uint8_t)(2 << 3 | core >> 1); c[1] = (uint8_t)((core & 1) << 7 | (p->stereo ? 2 : 1) << 3 | 4);   /* AAC-LC, 960 samples a frame */
  if (p->sbr) { c[2] = 0x56; c[3] = 0xe5; c[4] = (uint8_t)(0x80 | (p->dac48 ? 3 : 5) << 3); n = 5; if (p->ps) { c[4] |= 5; c[5] = 0x48; c[6] = 0x80; n = 7; } }
  if (NeAACDecInit2(a->h, c, (unsigned long)n, &rate, &ch) < 0) { dab_audio_close(a); return -1; } a->open = 1; return 0;
}
void dab_audio_frame(void *v, const dab_aac *p, const uint8_t *b, int n) {
  dab_audio *a = v; static int16_t o[1920 * 2]; NeAACDecFrameInfo f; const int16_t *s = 0; int want = p->sbr ? 1920 : 960, i, got = 0, first = 0;
  if ((!a->open || memcmp(&a->p, p, sizeof *p)) && start(a, p)) n = 0;
  if (n > 0) { memset(&f, 0, sizeof f); s = NeAACDecDecode(a->h, &f, (unsigned char *)b, (unsigned long)n); if (f.error || !s) s = 0; else if (!f.samples) first = 1; else got = f.channels ? (int)f.samples / f.channels : 0; if (got > 1920) got = 1920; }
  if (s && got) { a->good++; if (f.channels == 2) memcpy(o, s, (size_t)got * 4); else for (i = 0; i < got; i++) o[2 * i] = o[2 * i + 1] = s[i * f.channels]; }
  else { a->bad += !first;   /* the decoder's first frame only fills it */ got = want; memset(o, 0, (size_t)got * 4); }
  if (a->pcm) a->pcm(a->arg, o, got, a->rate);
}
