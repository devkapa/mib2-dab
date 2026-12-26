/* A USB radio stick with an RTL2832U, through librtlsdr */
#ifndef STICK_H
#define STICK_H
#include <stdint.h>
int stick_run(int hz, int power, void (*got)(const uint8_t *, uint32_t), void (*up)(void));   /* 0 no stick; otherwise comes back when it is gone. up(): it is ready. power: 1 = supply for an aerial with amplifier */
void stick_tune(uint32_t hz);
#endif
