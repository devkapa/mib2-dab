/* adts <in.aac> <out.raw>: HE-AAC v1/v2 files with FAAD2 as built here (1024-sample frames), to compare with another decoder */
#include <stdio.h>
#include <stdlib.h>
#include "neaacdec.h"
int main(int c, char **v) { static unsigned char b[1 << 22]; FILE *f = c > 2 ? fopen(v[1], "rb") : 0, *o = c > 2 ? fopen(v[2], "wb") : 0; long n, p; unsigned long r; unsigned char ch; NeAACDecHandle h = NeAACDecOpen(); NeAACDecFrameInfo i; int bad = 0, k = 0; if (!f || !o) return 1; n = (long)fread(b, 1, sizeof b, f); if ((p = NeAACDecInit(h, b, (unsigned long)n, &r, &ch)) < 0) return 1;
  while (p < n) { void *s = NeAACDecDecode(h, &i, b + p, (unsigned long)(n - p)); if (i.error || !i.bytesconsumed) { bad++; break; } p += (long)i.bytesconsumed; if (i.samples) fwrite(s, 2, i.samples, o); k++; }
  printf("%d frames, %d bad, %lu Hz, %d channels, sbr %d ps %d\n", k, bad, i.samplerate, i.channels, i.sbr, i.ps); return bad; }
