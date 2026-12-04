/*
  Simple DirectMedia Layer
  Copyright (C) 1997-2026 Sam Lantinga <slouken@libsdl.org>

  This software is provided 'as-is', without any express or implied
  warranty.  In no event will the authors be held liable for any damages
  arising from the use of this software.

  Permission is granted to anyone to use this software for any purpose,
  including commercial applications, and to alter it and redistribute it
  freely, subject to the following restrictions:

  1. The origin of this software must not be misrepresented; you must not
     claim that you wrote the original software. If you use this software
     in a product, an acknowledgment in the product documentation would be
     appreciated but is not required.
  2. Altered source versions must be plainly marked as such, and must not be
     misrepresented as being the original software.
  3. This notice may not be removed or altered from any source distribution.
*/

/*
 * KEEL: ALTERED SOURCE. This is SDL 3.4.2's src/libm/math_libm.h, changed for KEEL native:
 *   - the functions are named keel_fdlibm_* instead of SDL_uclibc_*, so they never collide with libc or with an SDL linked
 *     into the same binary (SDL vendors these same sources);
 *   - "SDL_internal.h" is replaced by the few definitions these sources used from it (below);
 *   - only the functions keel::dsin..dpow call are declared (sin, cos, tan, atan, atan2, exp, log, log10, pow, scalbn).
 * The fdlibm sources themselves (fdlibm_*.c) are unchanged apart from their #include lines. They are the reference KEEL's
 * TypeScript dmath was ported from and is tested against (native/vectors/dmath-table.txt); compiled with -ffp-contract=off
 * (set for the whole build) they give that table bit for bit.
 */

#ifndef keel_fdlibm_math_libm_h_
#define keel_fdlibm_math_libm_h_

#include <math.h>   /* fabs, floor, sqrt, copysign: exact IEEE operations, so the platform's are the reference's */
#include <stdint.h>
#include <string.h>

/* What these sources used from SDL_internal.h. */
#if defined(__BYTE_ORDER__) && defined(__ORDER_BIG_ENDIAN__) && (__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
#define SDL_FLOATWORDORDER 4321
#else
#define SDL_FLOATWORDORDER 1234 /* every KEEL target (x86-64, arm64) is little-endian */
#endif
#define SDL_BIG_ENDIAN 4321
#define SDL_LIL_ENDIAN 1234
#define SDL_UINT64_C(c) c##ULL
#define SDL_arraysize(a) (sizeof(a) / sizeof((a)[0]))
#define SDL_memset memset
#define SDL_zero(x) memset(&(x), 0, sizeof(x))
#define SDL_assert(x) ((void)0)
typedef uint64_t Uint64;

#ifdef __cplusplus
extern "C" {
#endif

/* Math routines from uClibc: http://www.uclibc.org */

extern double keel_fdlibm_atan(double x);
extern double keel_fdlibm_atan2(double y, double x);
extern double keel_fdlibm_cos(double x);
extern double keel_fdlibm_exp(double x);
extern double keel_fdlibm_log(double x);
extern double keel_fdlibm_log10(double x);
extern double keel_fdlibm_pow(double x, double y);
extern double keel_fdlibm_scalbn(double x, int n);
extern double keel_fdlibm_sin(double x);
extern double keel_fdlibm_tan(double x);

#ifdef __cplusplus
}
#endif

#endif /* keel_fdlibm_math_libm_h_ */
