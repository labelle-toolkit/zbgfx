/*
 * Force-included (-include) into the bgfx amalgamated build on Darwin
 * targets. See labelle-toolkit/labelle-assembler#833.
 *
 * From the macOS 27.2 SDK on, <math.h> no longer defines INFINITY and NAN
 * itself in this build (C++20 with __has_feature(modules)). It asks
 * <float.h> for them with __need_infinity_nan instead. Zig's bundled libc++
 * wraps <float.h> in an include guard, so once anything has included
 * <float.h> before <math.h>, as bgfx does, that request never reaches
 * clang's header and nothing defines them. Metal's headers, simd/math.h and
 * metal-cpp then fail with "use of undeclared identifier 'INFINITY'".
 *
 * This header includes the two in bgfx's order and only fills in what is
 * still missing, with clang's own spelling, so an SDK that defines them
 * (26.x and earlier) is left untouched and clang's float.h, which #undefs
 * and redefines them the same way, never conflicts.
 */
#ifndef ZBGFX_DARWIN_MATH_H
#define ZBGFX_DARWIN_MATH_H

#include <float.h>
#include <math.h>

#ifndef INFINITY
#define INFINITY (__builtin_inff())
#endif

#ifndef NAN
#define NAN (__builtin_nanf(""))
#endif

#endif /* ZBGFX_DARWIN_MATH_H */
