/* math builtins forwarded to libm (long double is double in rcc) */
#ifndef __RCC_BUILTIN_H
#define __RCC_BUILTIN_H
double __builtin_fabs(double) __asm__("fabs");
float __builtin_fabsf(float) __asm__("fabsf");
double __builtin_fabsl(double) __asm__("fabs");
double __builtin_floor(double) __asm__("floor");
float __builtin_floorf(float) __asm__("floorf");
double __builtin_floorl(double) __asm__("floor");
double __builtin_ceil(double) __asm__("ceil");
float __builtin_ceilf(float) __asm__("ceilf");
double __builtin_ceill(double) __asm__("ceil");
double __builtin_trunc(double) __asm__("trunc");
float __builtin_truncf(float) __asm__("truncf");
double __builtin_truncl(double) __asm__("trunc");
double __builtin_round(double) __asm__("round");
float __builtin_roundf(float) __asm__("roundf");
double __builtin_roundl(double) __asm__("round");
double __builtin_rint(double) __asm__("rint");
float __builtin_rintf(float) __asm__("rintf");
double __builtin_rintl(double) __asm__("rint");
double __builtin_nearbyint(double) __asm__("nearbyint");
float __builtin_nearbyintf(float) __asm__("nearbyintf");
double __builtin_nearbyintl(double) __asm__("nearbyint");
double __builtin_sqrt(double) __asm__("sqrt");
float __builtin_sqrtf(float) __asm__("sqrtf");
double __builtin_sqrtl(double) __asm__("sqrt");
double __builtin_cbrt(double) __asm__("cbrt");
float __builtin_cbrtf(float) __asm__("cbrtf");
double __builtin_cbrtl(double) __asm__("cbrt");
double __builtin_sin(double) __asm__("sin");
float __builtin_sinf(float) __asm__("sinf");
double __builtin_sinl(double) __asm__("sin");
double __builtin_cos(double) __asm__("cos");
float __builtin_cosf(float) __asm__("cosf");
double __builtin_cosl(double) __asm__("cos");
double __builtin_tan(double) __asm__("tan");
float __builtin_tanf(float) __asm__("tanf");
double __builtin_tanl(double) __asm__("tan");
double __builtin_asin(double) __asm__("asin");
float __builtin_asinf(float) __asm__("asinf");
double __builtin_asinl(double) __asm__("asin");
double __builtin_acos(double) __asm__("acos");
float __builtin_acosf(float) __asm__("acosf");
double __builtin_acosl(double) __asm__("acos");
double __builtin_atan(double) __asm__("atan");
float __builtin_atanf(float) __asm__("atanf");
double __builtin_atanl(double) __asm__("atan");
double __builtin_sinh(double) __asm__("sinh");
float __builtin_sinhf(float) __asm__("sinhf");
double __builtin_sinhl(double) __asm__("sinh");
double __builtin_cosh(double) __asm__("cosh");
float __builtin_coshf(float) __asm__("coshf");
double __builtin_coshl(double) __asm__("cosh");
double __builtin_tanh(double) __asm__("tanh");
float __builtin_tanhf(float) __asm__("tanhf");
double __builtin_tanhl(double) __asm__("tanh");
double __builtin_asinh(double) __asm__("asinh");
float __builtin_asinhf(float) __asm__("asinhf");
double __builtin_asinhl(double) __asm__("asinh");
double __builtin_acosh(double) __asm__("acosh");
float __builtin_acoshf(float) __asm__("acoshf");
double __builtin_acoshl(double) __asm__("acosh");
double __builtin_atanh(double) __asm__("atanh");
float __builtin_atanhf(float) __asm__("atanhf");
double __builtin_atanhl(double) __asm__("atanh");
double __builtin_exp(double) __asm__("exp");
float __builtin_expf(float) __asm__("expf");
double __builtin_expl(double) __asm__("exp");
double __builtin_exp2(double) __asm__("exp2");
float __builtin_exp2f(float) __asm__("exp2f");
double __builtin_exp2l(double) __asm__("exp2");
double __builtin_expm1(double) __asm__("expm1");
float __builtin_expm1f(float) __asm__("expm1f");
double __builtin_expm1l(double) __asm__("expm1");
double __builtin_log(double) __asm__("log");
float __builtin_logf(float) __asm__("logf");
double __builtin_logl(double) __asm__("log");
double __builtin_log2(double) __asm__("log2");
float __builtin_log2f(float) __asm__("log2f");
double __builtin_log2l(double) __asm__("log2");
double __builtin_log10(double) __asm__("log10");
float __builtin_log10f(float) __asm__("log10f");
double __builtin_log10l(double) __asm__("log10");
double __builtin_log1p(double) __asm__("log1p");
float __builtin_log1pf(float) __asm__("log1pf");
double __builtin_log1pl(double) __asm__("log1p");
double __builtin_logb(double) __asm__("logb");
float __builtin_logbf(float) __asm__("logbf");
double __builtin_logbl(double) __asm__("logb");
long __builtin_lround(double) __asm__("lround");
long __builtin_lroundf(float) __asm__("lroundf");
long __builtin_lroundl(double) __asm__("lround");
long long __builtin_llround(double) __asm__("llround");
long long __builtin_llroundf(float) __asm__("llroundf");
long long __builtin_llroundl(double) __asm__("llround");
long __builtin_lrint(double) __asm__("lrint");
long __builtin_lrintf(float) __asm__("lrintf");
long __builtin_lrintl(double) __asm__("lrint");
long long __builtin_llrint(double) __asm__("llrint");
long long __builtin_llrintf(float) __asm__("llrintf");
long long __builtin_llrintl(double) __asm__("llrint");
double __builtin_copysign(double, double) __asm__("copysign");
float __builtin_copysignf(float, float) __asm__("copysignf");
double __builtin_copysignl(double, double) __asm__("copysign");
double __builtin_fmod(double, double) __asm__("fmod");
float __builtin_fmodf(float, float) __asm__("fmodf");
double __builtin_fmodl(double, double) __asm__("fmod");
double __builtin_pow(double, double) __asm__("pow");
float __builtin_powf(float, float) __asm__("powf");
double __builtin_powl(double, double) __asm__("pow");
double __builtin_atan2(double, double) __asm__("atan2");
float __builtin_atan2f(float, float) __asm__("atan2f");
double __builtin_atan2l(double, double) __asm__("atan2");
double __builtin_hypot(double, double) __asm__("hypot");
float __builtin_hypotf(float, float) __asm__("hypotf");
double __builtin_hypotl(double, double) __asm__("hypot");
double __builtin_fmin(double, double) __asm__("fmin");
float __builtin_fminf(float, float) __asm__("fminf");
double __builtin_fminl(double, double) __asm__("fmin");
double __builtin_fmax(double, double) __asm__("fmax");
float __builtin_fmaxf(float, float) __asm__("fmaxf");
double __builtin_fmaxl(double, double) __asm__("fmax");
double __builtin_fdim(double, double) __asm__("fdim");
float __builtin_fdimf(float, float) __asm__("fdimf");
double __builtin_fdiml(double, double) __asm__("fdim");
double __builtin_remainder(double, double) __asm__("remainder");
float __builtin_remainderf(float, float) __asm__("remainderf");
double __builtin_remainderl(double, double) __asm__("remainder");
double __builtin_nextafter(double, double) __asm__("nextafter");
float __builtin_nextafterf(float, float) __asm__("nextafterf");
double __builtin_nextafterl(double, double) __asm__("nextafter");
static inline int __builtin_signbit(double x) { union { double d; unsigned long long u; } v; v.d = x; return (int)(v.u >> 63); }
static inline int __builtin_signbitf(float x) { union { float d; unsigned u; } v; v.d = x; return (int)(v.u >> 31); }
static inline int __builtin_signbitl(double x) { union { double d; unsigned long long u; } v; v.d = x; return (int)(v.u >> 63); }
static inline int __builtin_isfinite(double x) { union { double d; unsigned long long u; } v; v.d = x; return ((v.u >> 52) & 0x7ff) != 0x7ff; }
static inline int __builtin_isnormal(double x) { union { double d; unsigned long long u; } v; v.d = x; unsigned e = (unsigned)((v.u >> 52) & 0x7ff); return e != 0 && e != 0x7ff; }
static inline int __builtin_isgreater(double a, double b) { return a > b; }
static inline int __builtin_isless(double a, double b) { return a < b; }
static inline int __builtin_isgreaterequal(double a, double b) { return a >= b; }
static inline int __builtin_islessequal(double a, double b) { return a <= b; }
static inline int __builtin_isunordered(double a, double b) { return a != a || b != b; }
int __builtin_abs(int) __asm__("abs");
long __builtin_labs(long) __asm__("labs");
long long __builtin_llabs(long long) __asm__("llabs");
static inline void __builtin_ia32_sfence(void) {}
static inline void __builtin_ia32_lfence(void) {}
static inline void __builtin_ia32_mfence(void) {}
static inline void __builtin_ia32_pause(void) {}
#endif
