/* Forced into each CORE-MATH file (see CMakeLists.txt). Without hardware FMA, GCC turns __builtin_fma and its kin into
   calls to the C library, whose versions differ from platform to platform; these point them at our own exact ones
   instead (support.c), so the functions give the same bits everywhere. */
#ifndef REY_DMATH_BUILTINS_H
#define REY_DMATH_BUILTINS_H
double rey_dmath_fma(double x, double y, double z);
float rey_dmath_fmaf(float x, float y, float z);
double rey_dmath_roundeven(double x);
#define __builtin_fma rey_dmath_fma
#define __builtin_fmaf rey_dmath_fmaf
#define __builtin_roundeven rey_dmath_roundeven
#endif
