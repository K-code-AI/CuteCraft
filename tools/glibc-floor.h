/* The R36S image carries glibc 2.36. A cross toolchain built against a newer host
 * library binds a few ordinary calls to symbol versions that simply do not exist on
 * the device, and the loader stops before main() with
 * "version `GLIBC_2.38' not found" - the same silent instant exit a wrong SONAME gives.
 *
 * Each pin sends the call to the oldest version aarch64 glibc ever had, which is well
 * below 2.36. The name on the left of .symver has to differ from the one on the right,
 * hence the fox_ aliases and the macros that route our calls through them.
 * tools/build-device.sh checks afterwards that nothing newer is required, so a new call
 * that drags in a fresh version fails the build instead of the launch. */
#pragma once

/* __GLIBC__ only exists once features.h has been read, which is why this includes it
   instead of testing for it outright. */
#if defined(__aarch64__) && defined(__linux__)
#include <features.h>
#endif

#if defined(__aarch64__) && defined(__GLIBC__)

/* C23 parsing helpers: glibc 2.38+ redirects these behind our back. */
__asm__(".symver __isoc23_sscanf,sscanf@GLIBC_2.17");
__asm__(".symver __isoc23_scanf,scanf@GLIBC_2.17");
__asm__(".symver __isoc23_fscanf,fscanf@GLIBC_2.17");
__asm__(".symver __isoc23_strtol,strtol@GLIBC_2.17");
__asm__(".symver __isoc23_strtoul,strtoul@GLIBC_2.17");
__asm__(".symver __isoc23_strtoll,strtoll@GLIBC_2.17");
__asm__(".symver __isoc23_strtoull,strtoull@GLIBC_2.17");

/* libm got new entries in 2.38 and 2.43 for the same functions that have always been
   there; the old ones are still exported. */
#include <math.h>
__asm__(".symver fox_sqrtf,sqrtf@GLIBC_2.17");
__asm__(".symver fox_sqrt,sqrt@GLIBC_2.17");
__asm__(".symver fox_fmodf,fmodf@GLIBC_2.17");
__asm__(".symver fox_fmod,fmod@GLIBC_2.17");
__asm__(".symver fox_atan2f,atan2f@GLIBC_2.17");
__asm__(".symver fox_atan2,atan2@GLIBC_2.17");
extern float fox_sqrtf(float);
extern double fox_sqrt(double);
extern float fox_fmodf(float, float);
extern double fox_fmod(double, double);
extern float fox_atan2f(float, float);
extern double fox_atan2(double, double);
#define sqrtf fox_sqrtf
#define sqrt fox_sqrt
#define fmodf fox_fmodf
#define fmod fox_fmod
#define atan2f fox_atan2f
#define atan2 fox_atan2

#endif
