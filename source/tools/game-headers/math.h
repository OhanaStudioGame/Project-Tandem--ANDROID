#pragma once
#define NAN __builtin_nanf("")
#define INFINITY __builtin_inff()
#define isnan(x) __builtin_isnan(x)
#define isinf(x) __builtin_isinf(x)
#define isfinite(x) __builtin_isfinite(x)
#define signbit(x) __builtin_signbit(x)
double fabs(double);
float fabsf(float);
double sqrt(double);
float sqrtf(float);
double fma(double, double, double);
float fmaf(float, float, float);
double nearbyint(double);
double floor(double);
double ceil(double);
double ldexp(double, int);
double copysign(double, double);
