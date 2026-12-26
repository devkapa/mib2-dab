/* The unit's libm.so.2 (doubles in core registers, as its own programs pass them) */
#ifndef UNIT_MATH_H
#define UNIT_MATH_H
double sin(double), cos(double), pow(double, double), exp(double), log(double), log10(double), sqrt(double), floor(double), ceil(double), fabs(double);
#define M_PI 3.14159265358979323846
static inline long lrintf(float f) { long i; __asm__("vcvtr.s32.f32 %0, %1" : "=t"(f) : "t"(f)); __asm__("vmov %0, %1" : "=r"(i) : "t"(f)); return i; }
#endif
