/* mkiq <file> <frames>: a recording from the test transmitter (made-up stations 1201, 1202, 1203) */
#include "tx.h"
#include "enc960.h"
#include <stdio.h>
static tx_t T; static long at[TXN]; static void fill(void *a, int k, uint8_t *b, int n) { static const double hz[2] = { 1000, 1730 }; (void)a; enc_au(b, n, T.st[k].dac48 ? T.st[k].sbr ? 24000 : 48000 : T.st[k].sbr ? 16000 : 32000, at[k]++, hz, 12000); }
int main(int c, char **v) { static uint8_t b[(DAB_FRAME + 4096) * 2]; int n = c > 2 ? atoi(v[2]) : 24; FILE *f = c > 1 ? fopen(v[1], "wb") : 0; tx_chan ch = { 15, 1310, 20, .3, 150, 30 };
  tx_stn A[TXN] = { { 0x1201, "Digital One", { 1, 0, 3, 0, 0, 48, 64 }, 1, 1 }, { 0x1202, "Digital Two", { 1, 0, 2, 0, 60, 96, 96 }, 1, 0 }, { 0x1203, "Digital Three", { 1, 0, 3, 1, 700, 72, 128 }, 0, 1 } };
  if (!f) return 1; tx_init(&T, A, &ch, 4242); enc_init(); T.fill = fill; while (n--) fwrite(b, 2, tx_iq(&T, b, DAB_FRAME + 4096), f); return fclose(f); }
