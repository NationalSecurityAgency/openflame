#pragma once

//
// new bitops.h - v2.x
//
// macros/functions for bit-fiddling

// we include these first (**don't move them**) in the hope that things like
// _POSIX_C_SOURCE will have favorable/appropriate values afterwards.  If not,
// we catch that later via an #error and give the user advice on how to proceed.
#include <fcntl.h>
#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <string.h>
#include <unistd.h>

// early check for pre-c99 compiler
#if defined(__STDC__) && !defined(__cplusplus)
#if !defined(__STDC_VERSION__) || __STDC_VERSION__ < 199901L
#error "this header only supports C99 or better"
#endif
#endif

// decide whether current language supports hex float literals (c99 or c++17)
#undef LANGUAGE_SUPPORTS_HEX_FLOAT_LITERALS
#if defined(__cplusplus)
#if __cplusplus >= 201703L
#define LANGUAGE_SUPPORTS_HEX_FLOAT_LITERALS 1
#endif
#else
// not C++ - we already checked for C99 above
#define LANGUAGE_SUPPORTS_HEX_FLOAT_LITERALS 1
#endif

// Note: micro64.h includes stdbool.h and stdint.h
#include <micro64.h>

// eliminates GCC unused warnings:
#if defined(__GNUC__)
#define BITOPS_NOWARN __attribute__ ((unused))
#else
#define BITOPS_NOWARN
#endif

#if _POSIX_C_SOURCE >= 199309L || defined(_GNU_SOURCE) || _XOPEN_SOURCE >= 500
# define EXPECT_CLOCK_GETTIME 1
#endif

//                       SECTION 1:
//
//   Inlining and restricted pointers are c99 primitives
//

#ifndef INLINE
#define INLINE inline
#endif

#ifndef RESTRICT
#if defined(__NVCC__) || defined(__cplusplus)
#define RESTRICT __restrict__
#else
#define RESTRICT restrict
#endif
#endif

//                       SECTION 2:
//
//                         x86-64
//

#if defined(__x86_64) || defined(__x86_64__)

//                       SECTION 2a:
//
//                   x86-64 Cray compiler
//

#if defined(_CRAYC)

// Cray C only needs to add _trailz
#include <intrinsics.h>
#define BITOPS_HAVE_POPCNT         1
#define BITOPS_HAVE_POPPAR         1
#define BITOPS_HAVE_LEADZ          1
#undef BITOPS_HAVE_TRAILZ
#define BITOPS_HAVE_DSHIFTL        1
#define BITOPS_HAVE_DSHIFTR        1
#define BITOPS_HAVE_MASKL          1
#define BITOPS_HAVE_MASKR          1
#define BITOPS_HAVE_MASK           1
#define BITOPS_HAVE_INT_MULT_UPPER 1
#define BITOPS_HAVE_RTC            1

#if defined(__BMI2__) && defined(__GNUC__)

#define BITOPS_HAVE_PEXT 1
static INLINE uint64_t _pext (uint64_t x, uint64_t m)
{
  return _pext_u64(x, m);
}

#define BITOPS_HAVE_PDEP 1
static INLINE uint64_t _pdep (uint64_t x, uint64_t m)
{
  return _pdep_u64(x, m);
}

#endif // End: __BMI2__ && __GNUC__

//                       SECTION 2b:
//
//              x86-64 GNUC-compatible compiler
//
#elif defined(__GNUC__) || defined(__INTEL_COMPILER) || defined(__PGI) // x86-64, other compilers

#include <x86intrin.h>

// we now prefer the gcc/icc popcount builtin when available

#if __SSE4_2__ || __POPCNT__  // use builtin (can save a cycle vs __asm__; but s/w builtins are slower)

#define BITOPS_HAVE_POPCNT 1
static INLINE int64_t _popcnt (uint64_t x)
{
  return __builtin_popcountl(x);
}

#define BITOPS_HAVE_POPPAR 1
static INLINE int64_t _poppar (uint64_t x)
{
  return __builtin_parityl(x);
}

#elif BITOPS_HW_POPCNT  // use inline assembly

#define BITOPS_HAVE_POPCNT 1
static INLINE int64_t _popcnt (uint64_t x)
{
  int64_t ans;
  __asm__ ("popcnt %1,%0" : "=r" (ans) : "rm" (x));
  return ans;
}

#endif // End: which popcnt implementation

// leadz is a bit tricky to deal with

// PLAN: define _fast_lzcnt and _safe_leadz
//               fast -> lzcnt   safe -> bsr/cmovz

// then define _leadz to be the Intel intrinsic if __LZCNT__ is available
//                    to be _fast_leadz if __amdfam10__ || __3dNOW__ || __AVX2__
//                    to be _safe_leadz otherwise

// __LZCNT__ is available on Haswell and newer microarchitectures. The
// compiler can propagate constants through instrinsics, but not
// through inline assembly.

static INLINE int64_t _fast_leadz (uint64_t x)
{
  int64_t ans;

  // Nov '09: correct and fast on modern AMD, but not Intel as yet
  // Note: lzcnt uses the same opcode as bsr, but different prefix.
  //       So older chips will actually give incorrect results!
  __asm__("lzcnt %1,%0" : "=r" (ans) : "rm" (x));
  return ans;
}

// Nov '04: microcode on Opteron so not that great...
// Apr '07: very good on Intel Core 2
static INLINE int64_t _safe_leadz (uint64_t x)
{
  int64_t ans;

  // use BSR
  __asm__("bsr %1,%0" : "=r" (ans) : "rm" (x));
  ans = (x) ? ans : -1;

  return (63-ans);
}

#if __LZCNT__
#define BITOPS_HAVE_LEADZ 1
static INLINE int64_t _leadz (uint64_t x)
{
  return _lzcnt_u64(x);
}
#elif __amdfam10__ || __3dNOW__ || __AVX2__
#define BITOPS_HAVE_LEADZ 1
static INLINE int64_t _leadz (uint64_t x)
{
  return _fast_leadz(x);
}
#else
#define BITOPS_HAVE_LEADZ 1
static INLINE int64_t _leadz (uint64_t x)
{
  return _safe_leadz(x);
}
#endif // End: which leadz implementation

// double shifts, for shift amounts 0..63

// shld and shrd allow memory operands for the destination, but this
// is a little hairy to express in inline assembly.

#define BITOPS_HAVE_DSHIFTL63 1
static INLINE uint64_t _dshiftl63 (uint64_t x, uint64_t y, int64_t s)
{
  if (__builtin_constant_p(s))
    __asm__("shld %2,%1,%0" : "+r" (x) : "r" (y), "N" (s & 0xff));
  else
    __asm__("shld %1,%0" : "+r" (x) : "r" (y), "c" (s));
  return x;
}

#define BITOPS_HAVE_DSHIFTR63 1
static INLINE uint64_t _dshiftr63 (uint64_t x, uint64_t y, int64_t s)
{
  if (__builtin_constant_p(s))
    __asm__("shrd %2,%1,%0" : "+r" (y) : "r" (x), "N" (s & 0xff));
  else
    __asm__("shrd %1,%0" : "+r" (y) : "r" (x), "c" (s));
  return y;
}

#define BITOPS_HAVE_INT_MULT_UPPER 1
static INLINE uint64_t _int_mult_upper (uint64_t x, uint64_t y)
{
  uint64_t ans;

#if defined(__PGI)  // Why doesn't the more concise asm() work??
  __asm__ ("mov %1, %%rax ; mul %2 ; mov %%rdx,%0" :  "=r" (ans) : "r" (x), "r" (y) : "rax", "rdx");
#else
  // better asm
  __asm__ ("mul %2" : "=d" (ans), "+a" (x) : "r" (y));
#endif
  return ans;
}

#define BITOPS_HAVE_RTC 1
static INLINE uint64_t _rtc (void)
{
  uint64_t ans;
  uint32_t hi=0, lo=0;

  __asm__ volatile ("rdtsc" : "=a" (lo), "=d" (hi));
  ans = hi;
  ans = (ans << 32) | lo;
  return ans;
}

#if defined(__BMI2__) || defined(__AVX2__)

#include <immintrin.h>

#define BITOPS_HAVE_PEXT 1
static INLINE uint64_t _pext (uint64_t x, uint64_t m)
{
  return _pext_u64(x, m);
}

#define BITOPS_HAVE_PDEP 1
static INLINE uint64_t _pdep (uint64_t x, uint64_t m)
{
  return _pdep_u64(x, m);
}
#endif // End: __BMI2__/__AVX2__

#if defined(__BMI__)
#define BITOPS_HAVE_TRAILZ 1
static INLINE int64_t _trailz (uint64_t x)
{
  return _tzcnt_u64(x);
}

#endif // End: __BMI2__/__AVX2__

#if !defined(BITOPS_HAVE_TRAILZ)
#define BITOPS_HAVE_TRAILZ 1
// enabled as of April 2007
// Nov '04: microcode on Opteron so not that great...
// Apr '07: very good on Intel Core 2
static INLINE int64_t _trailz (uint64_t x)
{
  int64_t ans;

  __asm__("bsf %1,%0" : "=r" (ans) : "r" (x));
  ans = (x) ? ans : 64;

  return ans;
}
#endif

#endif // End: GNUC-compatible compilers

#endif // End: SECTION 2

//                       SECTION 3:
//
//                        PowerPC
//

#if defined(__PPC__) || defined(__POWERPC__) || defined(__ppc__) || defined(__powerpc__)

//                       SECTION 3a:
//
//                          xlc
//

#if defined(__IBMC__) || defined(__IBMCPP__)

#if defined(__cplusplus)
#include <builtins.h>
#endif

#define BITOPS_HAVE_POPCNT 1
static INLINE int64_t _popcnt (uint64_t x)
{
  return __popcnt8(x);
}

#define BITOPS_HAVE_POPPAR 1
static INLINE int64_t _poppar (uint64_t x)
{
  return __poppar8(x);
}

#define BITOPS_HAVE_LEADZ 1
static INLINE int64_t _leadz (uint64_t x)
{
  return __cntlz8(x);
}

#define BITOPS_HAVE_TRAILZ 1
static INLINE int64_t _trailz (uint64_t x)
{
  return __cnttz8(x);
}

#if defined(__64BIT__)
#define BITOPS_HAVE_INT_MULT_UPPER 1
static INLINE uint64_t _int_mult_upper (uint64_t x, uint64_t y)
{
  return __mulhdu(x, y);
}
#endif

// Note (Mar '11): on Power 7 mftb seems to run at 512 MHz

#define BITOPS_HAVE_RTC 1
static INLINE uint64_t _rtc (void)
{
  uint64_t ret;

  __fence();
  ret = __mftb();
  __fence();

  return ret;
}

//                       SECTION 3b:
//
//               PPC GNUC-compatible compilers
//

#elif defined(__GNUC__)

#define BITOPS_HAVE_POPCNT 1
static INLINE int64_t _popcnt (uint64_t x)
{
  int64_t ans;

  __asm__ ("popcntd %0, %1" : "=r" (ans) : "r" (x));
  return ans;
}

#define BITOPS_HAVE_POPPAR 1
static INLINE int64_t _poppar (uint64_t x)
{
  return _popcnt(x)&1;
}

#define BITOPS_HAVE_LEADZ 1
static INLINE int64_t _leadz (uint64_t x)
{
  int64_t ans;

  __asm__ ("cntlzd %0, %1" : "=r" (ans) : "r" (x));
  return ans;
}

#define BITOPS_HAVE_TRAILZ 1
static INLINE int64_t _trailz (uint64_t x)
{
  return _popcnt ((~x) & (x-1));
}

#define BITOPS_HAVE_INT_MULT_UPPER 1
static INLINE uint64_t _int_mult_upper (uint64_t x, uint64_t y)
{
  uint64_t ans;

  __asm__ ("mulhdu %0,%1,%2" : "=r" (ans) : "r" (x) , "r" (y));
  return ans;
}

#define BITOPS_HAVE_RTC 1
static INLINE uint64_t _rtc (void)
{
  uint64_t ret;

  __asm__ volatile ("mftb %0" : "=r" (ret));

  return ret;
}

#endif // End: GNUC-compatible compilers

#endif // End: SECTION 3

//                       SECTION 4:
//
//                         ARM64
//

#if defined(__aarch64__)

// here we assume (for now) GCC compatibility

#define BITOPS_HAVE_POPCNT 1
static INLINE int64_t _popcnt (uint64_t x)
{
  return __builtin_popcountl(x);
}

#define BITOPS_HAVE_POPPAR 1
static INLINE int64_t _poppar (uint64_t x)
{
  return __builtin_parityl(x);
}

#define BITOPS_HAVE_LEADZ 1
static INLINE int64_t _leadz (uint64_t x)
{
  return x == 0 ? 64 : __builtin_clzl(x);
}

#define BITOPS_HAVE_TRAILZ 1
static INLINE int64_t _trailz (uint64_t x)
{
  return x == 0 ? 64 : __builtin_ctzl(x);
}

#define BITOPS_HAVE_INT_MULT_UPPER 1
static INLINE uint64_t _int_mult_upper (uint64_t x, uint64_t y)
{
  uint64_t ans;

  __asm__("umulh %0,%1,%2" : "=r" (ans) : "r" (x) , "r" (y));
  return ans;
}

#endif // End: SECTION 4

//                       SECTION 5:
//
//                Software Implementations
//

//                       SECTION 5a:
//
//                         Masks
//
#define BITOPS_MASK1BIT    UINT64_C(0x5555555555555555)
#define BITOPS_MASK2BITS   UINT64_C(0x3333333333333333)
#define BITOPS_MASK4BITS   UINT64_C(0x0f0f0f0f0f0f0f0f)
#define BITOPS_MASK8BITS   UINT64_C(0x00ff00ff00ff00ff)
#define BITOPS_MASK16BITS  UINT64_C(0x0000ffff0000ffff)
#define BITOPS_MASK32BITS  UINT64_C(0x00000000ffffffff)
#define BITOPS_ZERO64      UINT64_C(0x0)
#define BITOPS_ONE64       UINT64_C(0xffffffffffffffff)

#if !BITOPS_HAVE_MASKL
#define BITOPS_HAVE_MASKL 1
#define _maskl(x)        (((x) == 0) ? BITOPS_ZERO64 : (BITOPS_ONE64 << (64-(x))))
#endif

#if !BITOPS_HAVE_MASKR
#define BITOPS_HAVE_MASKR 1
#define _maskr(x)        (((x) == 0) ? BITOPS_ZERO64 : (BITOPS_ONE64 >> (64-(x))))
#endif

#if !BITOPS_HAVE_MASK
#define BITOPS_HAVE_MASK 1
#define _mask(x)         (((x) < 64) ? _maskl(x)     : _maskr(2*64 - (x)))
#endif

//                       SECTION 5b:
//
//                     Byte swapping / bit swapping
//

// generalized bit reverse of x under the control of the 6-bit mask c
// (see Hacker's Delight, Section 7-1)
static INLINE uint64_t _gen_bitrev (uint64_t x, int c)
{
  if (c & 0x01)  x = ((x & BITOPS_MASK1BIT)   <<  1) | ((x >>  1) & BITOPS_MASK1BIT);
  if (c & 0x02)  x = ((x & BITOPS_MASK2BITS)  <<  2) | ((x >>  2) & BITOPS_MASK2BITS);
  if (c & 0x04)  x = ((x & BITOPS_MASK4BITS)  <<  4) | ((x >>  4) & BITOPS_MASK4BITS);
  if (c & 0x08)  x = ((x & BITOPS_MASK8BITS)  <<  8) | ((x >>  8) & BITOPS_MASK8BITS);
  if (c & 0x10)  x = ((x & BITOPS_MASK16BITS) << 16) | ((x >> 16) & BITOPS_MASK16BITS);
  if (c & 0x20)  x = ((x & BITOPS_MASK32BITS) << 32) | ((x >> 32) & BITOPS_MASK32BITS);

  return x;
}

static INLINE uint64_t _byteswap64 (uint64_t x)
{
#ifdef __GNUC__
  return __builtin_bswap64(x);
#else  
  return _gen_bitrev(x, 0x38);  // 0x38 -> swap 8, 16 and 32
#endif
}

// byte-swapping
static INLINE uint32_t _byteswap32 (uint32_t x)
{
#ifdef __GNUC__
  return __builtin_bswap32(x);
#else  
  x = ( x               << 16) | ( x >> 16              );
  x = ((x & 0x00ff00ff) <<  8) | ((x >>  8) & 0x00ff00ff);
  return x;
#endif  
}

// reverse entire word
static INLINE uint64_t _reverse64 (uint64_t x)
{
  return _gen_bitrev(x, 0x3f);
}

//                       SECTION 5c:
//
//          Fallbacks for fully-supported intrinsics
//
#if !BITOPS_HAVE_POPCNT
#define BITOPS_HAVE_POPCNT 1
static INLINE int64_t _popcnt (uint64_t x)
{
  x = x - ((x >> 1) & BITOPS_MASK1BIT);
  x = ((x >> 2) & BITOPS_MASK2BITS) + (x & BITOPS_MASK2BITS);
  x = ((x >> 4) + x) & BITOPS_MASK4BITS;
  // preferred on machines with fast 64-bit multiply
  x = x * UINT64_C(0x0101010101010101);
  return (x >> 56);
}
#endif

#if !BITOPS_HAVE_POPPAR
#define BITOPS_HAVE_POPPAR 1
static INLINE int64_t _poppar (uint64_t x)
{
  // Note: gcc may vectorize this code, which is sort of amazing, but can actually _reduce_ performance
  x ^= x << 1;
  x ^= x << 2;
  x = (x & UINT64_C(0x8888888888888888)) * UINT64_C(0x1111111111111111);
  //return (x & _maskl(1)) ? 1 : 0;  // this will inhibit vectorization
  return x >> 63;
}
#endif

#if !BITOPS_HAVE_LEADZ
#define BITOPS_HAVE_LEADZ 1
static INLINE int64_t _leadz (uint64_t x)
{
  // propogate 1's
  x |= x >>  1;
  x |= x >>  2;
  x |= x >>  4;
  x |= x >>  8;
  x |= x >> 16;
  x |= x >> 32;

  // popcnt(~x) == # of leading zeroes
  return _popcnt(~x);
}
#endif

#if !BITOPS_HAVE_TRAILZ
#define BITOPS_HAVE_TRAILZ 1
static INLINE int64_t _trailz (uint64_t x)
{
  return _popcnt((~x) & (x-1));
}
#endif

#if !BITOPS_HAVE_DSHIFTL
#if !BITOPS_HAVE_DSHIFTL63
#define BITOPS_HAVE_DSHIFTL63 1
static INLINE uint64_t _dshiftl63(uint64_t x, uint64_t y, int64_t n) {
  return (n ==  0) ? x : (x<<n)|(y>>(64-n));
}
#endif

#define BITOPS_HAVE_DSHIFTL 1
static INLINE uint64_t _dshiftl(uint64_t x, uint64_t y, int64_t n) {
  return (n == 64) ? y : _dshiftl63(x, y, n);
}
#endif

#if !BITOPS_HAVE_DSHIFTR
#if !BITOPS_HAVE_DSHIFTR63
#define BITOPS_HAVE_DSHIFTR63 1
static INLINE uint64_t _dshiftr63(uint64_t x, uint64_t y, int64_t n) {
  return (n ==  0) ? y : (y>>n)|(x<<(64-n));
}
#endif

#define BITOPS_HAVE_DSHIFTR 1
static INLINE uint64_t _dshiftr(uint64_t x, uint64_t y, int64_t n) {
  return (n == 64) ? x : _dshiftr63(x, y, n);
}
#endif

#if !BITOPS_HAVE_INT_MULT_UPPER
#warning "using s/w emulation for _int_mult_upper"
#define BITOPS_HAVE_INT_MULT_UPPER 1
static INLINE uint64_t _int_mult_upper (uint64_t a, uint64_t b)
{
  uint64_t a_lo = (uint32_t) a;
  uint64_t a_hi = a >> 32;
  uint64_t b_lo = (uint32_t) b;
  uint64_t b_hi = b >> 32;

  uint64_t a_x_b_hi  = a_hi * b_hi;
  uint64_t a_x_b_mid = a_hi * b_lo;
  uint64_t b_x_a_mid = a_lo * b_hi;
  uint64_t a_x_b_lo  = a_lo * b_lo;

  uint64_t carry_bit =
    ((uint64_t)(uint32_t) a_x_b_mid + (uint64_t)(uint32_t) b_x_a_mid
     + (a_x_b_lo >> 32) ) >> 32;

  return a_x_b_hi + (a_x_b_mid >> 32) + (b_x_a_mid >> 32) + carry_bit;
}
#endif

#if !BITOPS_HAVE_RTC
#define BITOPS_HAVE_RTC 1

// soundess check for exposing struct timespec and clock_gettime
#if !defined(EXPECT_CLOCK_GETTIME)
#error No feature test macro defined that indicates support for clock_gettime() (tried: _POSIX_C_SOURCE >= 199309L, _GNU_SOURCE, _XOPEN_SOURCE >= 500). Define one of those before including bitops.h, or direct your compiler to use an appropriate standard such as gnu11.
#endif

static INLINE uint64_t _rtc (void)
{
  uint64_t ret = 0;

  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  ret  = ts.tv_sec;
  ret *= UINT64_C(1000000000);
  ret += ts.tv_nsec;

  return ret;
}
#endif

//                       SECTION 5d:
//
//                    Legacy intrinsics
//

// No special hardware for these operations but some older codes depend on them.
#if defined(_CRI_COMPATIBLE_)
//#if (_CRI_COMPATIBLE_ != 0) // Enable unless turned off by user defining _CRI_COMPATIBLE_ to 0

#if !defined(_gbits)
static INLINE uint64_t _gbits (uint64_t x, int c, int n)
{
  return (x >> n) & _maskr(c);
}
#endif

#if !defined(_gbit)
static INLINE uint64_t _gbit (uint64_t x, int n)
{
  return _gbits(x, 1, n);
}
#endif

#if !defined(_pbits)
static INLINE uint64_t _pbits (uint64_t x, int c, int n, uint64_t y)
{
  y  &= _maskr(c);          // grab bits from y
  x  &= ~(_maskr(c) << n);  // open a 'hole' in x
  return (x ^ (y << n));    // replace with y
}
#endif

#if !defined(_pbit)
static INLINE uint64_t _pbit (uint64_t x, int n, uint64_t y)
{
  return _pbits(x, 1, n, y);
}
#endif

#endif // _CRI_COMPATIBLE_

// End: SECTION 5

//                       SECTION 6:
//
//       portable set of prefetching macros
//
// Syntax is _prefetch[_SUFFIX] where SUFFIX can be any
// combination of f, n, x in that order.
//   f -> allow page faults
//   n -> non-temporal
//   x -> exclusive/modify intent
//
// Not all machines support all variants, so we will perform replacements
// as necessary, e.g. _pretetch_fx -> _prefetch_x.
//
// Care must be taken with 'f' in particular since prefetching off
// the end of any array in this case could cause SEGV.
//
// Note: most evidence to date suggests exclusive has no effect,
//   or a negative effect on codes.  We have it here because most
//   machines support it, but also to allow for easier experimentation
//   with this type of prefetch.
//
// Note: PGI is excluded; it exposes prefetching via #pragmas instead
//   of builtins.

#if (defined(__GNUC__) || defined(__INTEL_COMPILER)) && !defined(__PGI)

// March 2017 - switch to GCC __builtin_prefetch
//              I tested ICC support
//              online docs for XLC (13.x) also claim to support this
// Note: we'll need to add clang support at some point...
//
// __builtin_prefetch(ADDR,RW,LOCALITY)
// RW=0 for read-only, RW=1 for read/write
// LOCALITY in [0,3]  0->no temporal locality, 3->high temporal locality

#define _prefetch(a)     __builtin_prefetch((a),0,3)
#define _prefetch_n(a)   __builtin_prefetch((a),0,0)
#define _prefetch_x(a)   __builtin_prefetch((a),1,3)
#define _prefetch_nx(a)  __builtin_prefetch((a),1,0)

#elif defined(__IBMC__) || defined(__IBMCPP__)

#define _prefetch   __dcbt
#define _prefetch_x __dcbtst

#endif  // End: __builtin_prefetch macros

//
// Fill in gaps for missing variants.  I consider "fault"
// to be the most esoteric variant, so drop it first.
//
#ifndef _prefetch
#define _prefetch
#endif

#ifndef _prefetch_f
#define _prefetch_f _prefetch
#endif

#ifndef _prefetch_n
#define _prefetch_n _prefetch
#endif

#ifndef _prefetch_x
#define _prefetch_x _prefetch
#endif

#ifndef _prefetch_fn
#define _prefetch_fn _prefetch_n
#endif

#ifndef _prefetch_fx
#define _prefetch_fx _prefetch_x
#endif

#ifndef _prefetch_nx
#define _prefetch_nx _prefetch_n
#endif

#ifndef _prefetch_fnx
#define _prefetch_fnx _prefetch_nx
#endif

//  End: SECTION 6

//                       SECTION 7:
//
// routines for accelerating division with fixed divisor
// requires _int_mult_upper
// currently we only allow for 63-bit numerators but this
// restriction may be lifted in the future
//
// Usage:
//   first call _divbymul_prep() to precompute for division by d
//   then call _divbymul63 to quickly compute x/d where x <= 2^63

typedef struct {
  int64_t shift;
  uint64_t magic;
} divbymul_t;

static INLINE
uint64_t _divbymul63       (uint64_t numerator, divbymul_t div)
{
  // note: only works if numerator <= 2^63
  return _int_mult_upper (numerator, div.magic) >> div.shift;
}

static BITOPS_NOWARN
int64_t  _divbymul_prep    (uint64_t divisor, divbymul_t *div)
{
  int64_t k, shift;
  uint64_t magic;

  if (divisor <= 1) {
    // we set these just to eliminate potential compiler warnings
    // [also might help clue the user in that there is a problem...]
    div->magic = 0;
    div->shift = 0;
    return 1;  // invalid
  }

  shift = 63 - _leadz(divisor-1);
  magic = (~UINT64_C(0)) / divisor;
  for (k = 1; k <= shift; k++) {
    magic <<= 1;
    magic += _int_mult_upper(magic+1, divisor) < (UINT64_C(1) << k);
  }
  magic += _int_mult_upper(magic, divisor) < (UINT64_C(1) << k);

  div->magic = magic;
  div->shift = shift;
  return 0;
}

// End: SECTION 7

//                       SECTION 8:
//
//           Fast RNG and good seeding functions

//
//                       SECTION 8a:
//
//           fast 64-bit random number generator
//             (reasonably free of properties)

#define _BR_LG_TABSZ_   7
#define _BR_TABSZ_      (INT64_C(1)<<_BR_LG_TABSZ_)

typedef struct {
  uint64_t hi, lo, ind;
  uint64_t tab[_BR_TABSZ_];
} brand_t;

#define _BR_64STEP_(H,L,A,B) {                          \
    uint64_t __x;                                       \
    __x = (H) ^ ((H) << (A)) ^ ((L) >> (64-(A)));       \
    (H) = (L) | ((__x) >> ((B)-64));                    \
    (L) = __x << (128 - (B));                           \
  }

static INLINE uint64_t brand (brand_t *p)
{
  uint64_t hi=p->hi, lo=p->lo, i=p->ind, ret;

  ret = p->tab[i];

  // 64-step a primitive trinomial LRS:  0, 45, 118
  _BR_64STEP_(hi,lo,45,118);

  p->tab[i] = ret + hi;

  p->hi  = hi;
  p->lo  = lo;
  p->ind = hi & _maskr(_BR_LG_TABSZ_);

  return ret;
}

static INLINE double dbrand (brand_t *p)
{
  uint64_t x = brand(p) & _maskr(53);

#if LANGUAGE_SUPPORTS_HEX_FLOAT_LITERALS
  return 0x1.0p-53 * x;
  // Note 0x1.0p-53 ~= 1.11022302462515654042e-16
#else
  return 1.11022302462515654042e-16 * x;
#endif
}

// modern initialization

static BITOPS_NOWARN
void brand_init (brand_t *p, uint64_t val)
{
  uint64_t hi;
  uint64_t lo;

  // random values, odd if used in multiply:
  hi = UINT64_C(0x9ccae22ed2c6e578) ^ (val * UINT64_C(0x55603f8272b1b63b));
  lo = UINT64_C(0xce4db5d70739bd22) & _maskl(118-64);

  // fill once with 64-stepping of 0, 33, 118 plus LCG plus carry-out
  uint64_t add = 0x1;
  for (int i = 0; i < _BR_TABSZ_; i++) {
    _BR_64STEP_(hi,lo,33,118);
    add = add * UINT64_C(0x25dd85d23bfa4303) + UINT64_C(0xe9f2c1cfb847f7f5);
    uint64_t x = hi + add;
    x += (x < hi) ? 1 : 0;
    p->tab[i] = x;
  }
  // random values, odd if used in multiply:
  hi = UINT64_C(0x3b53ab004b26fe0b) ^ (val * UINT64_C(0xb143ae34e86e5179));
  lo = UINT64_C(0xca88b0f4680ba488) & _maskl(118-64);

  // accumulate with reordered output of 0, 45, 118 plus carry-out
  for (int i = 0; i < _BR_TABSZ_; i++) {
    int j = (6 + 11*i) & (_BR_TABSZ_-1);

    _BR_64STEP_(hi,lo,45,118);
    p->tab[j] += hi;
    p->tab[j] += (p->tab[j] < hi) ? 1 : 0;
  }

  // runup
  p->ind = _BR_TABSZ_/2;
  p->hi  = hi;
  p->lo  = lo;
  for (int i = 0; i < 32; i++) {
    brand(p);
  }
}


//                       SECTION 8b:
//                      
//          functions to get 64-bit random seeds

#define BITOPS_HAVE_RAND 1  // inform apps of the capability

enum rand_e {
  rand_default     = 0x0,        // special value (use first of 'recommended ones' that works)
  rand_rdrand      = 0x1,        // bit-mask (recommended, if available)
  rand_dev_urandom = 0x2,        // bit-mask (recommended, if available)
  rand_dev_random  = 0x4,        // bit-mask (can block arbitrarily long)
  rand_rdseed      = 0x8,        // bit-mask (high quality, but ~10X the cost of rdrand)
  // Note: typically only add to this list above, don't reorder.  However, if popc(m) > 1
  //       then realize that smaller valued cases (i.e. LO bits) are tried first.
  rand_use_any     = 0x7fffffff  // use any available
};


// Note: helper function not intended to be called by users directly
static 
int rand_do_reads (uint64_t out[], const int count, const char path[])
{
  // we'll read up to 4KiB at a time to reduce overhead,
  // but we'll fail (ret = -1) in case of any I/O error
  ssize_t max_bytes = 4096;
  ssize_t bytes_remaining = count * sizeof(uint64_t);
  uint8_t *ptr = (uint8_t *) &out[0];

  int fd = open(path, O_RDONLY);
  if (fd < 0)
    goto STOP;

  while (bytes_remaining > 0) {
    ssize_t to_read = (bytes_remaining < max_bytes) ? bytes_remaining : max_bytes;
    ssize_t rd_ret = read(fd, ptr, to_read);
    if (rd_ret <= 0) {
      // on no progress or error we give up
      goto STOP;
    }
    if (0 && rd_ret < max_bytes && rd_ret < bytes_remaining)
      printf("partial read  %zd\n", rd_ret);  // Note: happens with /dev/random
    
    ptr             += rd_ret;
    bytes_remaining -= rd_ret;
  }

STOP:
  if (fd >= 0) {
    close(fd);
  }
  if (bytes_remaining > 0)
    return -1;  // failure
  else
    return 0;  // success
}

// 1 on success, 0 on failure
static inline int 
bitops_rdseed (uint64_t *x)
{
  (void)x;
  
#if __RDSEED__
  for (int i = 0; i < 1000; ++i) {
#ifdef __INTEL_COMPILER
    unsigned long seed = 0;
#else
    unsigned long long seed = 0;
#endif
    if (_rdseed64_step(&seed)) {
      *x = seed;
      return 1;
    }
  }
#endif
  
  // failed after retries or just not available
  return 0;
}

// returns 0 on success, -1 on failure

static 
int rand_get_system (uint64_t out[], int count, int opt)
{
  if (count <= 0)
    return -1;  // didn't make any
  if (count == 0)
    return 0;  // nothing to do

  if (rand_default == opt)
    // by default use rdrand and fall back on /dev/urandom
    opt = rand_rdrand | rand_dev_urandom;

  // try these from most preferred to least preferred order:
#if __RDRND__ 
  if (opt & rand_rdrand) {
    int j = 0;
    for (int i = 0; i < (count + 10) && j < count; i++) {
      unsigned long long x;
      if (0 ==__builtin_ia32_rdrand64_step(&x))
        continue;  // try again
      out[j++] = x;
      //printf("i %8d  j %8d\n", i, j);
    }
    if (j == count)
      return 0;  // SUCCESS
  }
#endif

  if (opt & rand_rdseed) {
    int i;
    for (i = 0; i < count ; ++i) {
      uint64_t x;
      if (0 == bitops_rdseed(&x))
        break;  // failed
      out[i] = x;
      //printf("i %8d  %016lx  %2ld\n", i, out[i], _popcnt(out[i]));
    }
    if (i == count)
      return 0;  // SUCCESS
  }

  if (opt & rand_dev_urandom) {
    if (0 == rand_do_reads(out, count, "/dev/urandom"))
      return 0;  // SUCCESS
  }

  if (opt & rand_dev_random) {
    if (0 == rand_do_reads(out, count, "/dev/random"))
      return 0;  // SUCCESS
  }

  return -1;  // FAILURE
}

static BITOPS_NOWARN
uint64_t rand_get1_system (int opt)
{
  uint64_t word;

  if (0 == rand_get_system(&word, 1, opt))
    return word;

  fprintf(stdout, "couldn't make a random word for opt %d ... aborting\n", opt);
  fprintf(stderr, "couldn't make a random word for opt %d ... aborting\n", opt);
  // we call abort in case we're in a parallel job so it doesn't hang if other PE proceed:
  abort();
}

//  End: SECTION 8

//                       SECTION 9:
//
// timing / timer routines based on clock_gettime
// Note: will typically be more expensive than _rtc or actimer_*
//
// btimer_wall(void) - number of seconds since (some unknown) epoch
// btimer_init(void) - init timer to now and return it
// btimer_elapsed(*) - return time since last timer reset/init
// btimer_update(*)  - compute elapsed time and return it, after resetting timer to now

#if 0 == BTIMER_USE_GTOD

// soundness check for exposing struct timespec and clock_gettime
#if !defined(EXPECT_CLOCK_GETTIME)
#error No feature test macro defined that indicates support for clock_gettime() (tried: _POSIX_C_SOURCE >= 199309L, _GNU_SOURCE, _XOPEN_SOURCE >= 500). Define one of those before including bitops.h, or direct your compiler to use an appropriate standard such as gnu11.
#endif

static INLINE double btimer_wall (void)
{
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec + ts.tv_nsec*1.0e-9;  // Note: mul by recip much faster than div
}

#else // deprecated

static INLINE double btimer_wall (void)
{
  struct timeval tp;
  gettimeofday(&tp, NULL);
  return tp.tv_sec + tp.tv_usec*1.0e-6;  // Note: mul by recip much faster than div
}

#endif  // End: BTIMER_USE_GTOD cases

typedef struct { double epoch; } btimer_t;

static BITOPS_NOWARN
btimer_t btimer_init     (void)
{
  btimer_t bt;
  bt.epoch = btimer_wall();
  return bt;
}

static BITOPS_NOWARN
double btimer_elapsed    (btimer_t *bt)
{
  return btimer_wall() - bt->epoch;
}

static BITOPS_NOWARN
double btimer_update     (btimer_t *bt)
{
  double then = bt->epoch;
  double now  = btimer_wall();

  bt->epoch = now;
  return now - then;
}

#define BITOPS_HAVE_VTIMER 1  // inform apps of the capability

typedef struct {
  int       n_timers;  // total number of timers
  int       last;      // index of timer last started or updated
  // per-timer arrays:
  btimer_t *bt;        // the btimer
  double   *secs;      // sum of seconds
  double   *secs2;     // sum of seconds^2
  long     *n_obs;     // number of observations
  char    **name;      // the label/name
} vtimer_t;

static
void vtimer_destroy (vtimer_t *t)
{
  if (NULL == t) {
    fprintf(stderr, "WARNING: destroy on null vtimer_t\n");
    return;
  }
  free(t->bt);
  free(t->secs);
  free(t->secs2);
  free(t->n_obs);
  free(t->name);
  memset(t, 0, sizeof(*t));
}

static
void vtimer_reset (vtimer_t *t, int idx)
{
  if (idx < 0 || idx >= t->n_timers)
    return;
  
  t->bt   [idx] = btimer_init();
  t->secs [idx] = 0.;
  t->secs2[idx] = 0.;
  t->n_obs[idx] = 0;
  t->name [idx] = NULL;
  t->last       = idx;
}

static
void vtimer_reset_all (vtimer_t *t)
{
  for (int i = 0; i < t->n_timers; ++i)
    vtimer_reset(t, i);
}

static BITOPS_NOWARN
vtimer_t vtimer_create (int n_timers)
{
  vtimer_t t;
  memset(&t, 0, sizeof(t));

  if (n_timers <= 0) {
    fprintf(stderr, "timers create called with invalid n_timers\n");
    goto FAILED;
  }
  
  if (NULL == (t.bt    = (btimer_t *)malloc(n_timers * sizeof(btimer_t)))) goto FAILED;
  if (NULL == (t.secs  = (double *)  malloc(n_timers * sizeof(double))))   goto FAILED;
  if (NULL == (t.secs2 = (double *)  malloc(n_timers * sizeof(double))))   goto FAILED;
  if (NULL == (t.n_obs = (long *)    malloc(n_timers * sizeof(long))))     goto FAILED;
  if (NULL == (t.name  = (char **)   malloc(n_timers * sizeof(char *))))   goto FAILED;

  t.n_timers = n_timers;
  vtimer_reset_all(&t);

  // success
  return t;

FAILED:
  fprintf(stderr,
          "failed allocation for %d timer elements - timers not active\n",
          n_timers);
  // make sure no memory is being held
  vtimer_destroy(&t);
  return t;
}

#define vtimer_start(T, IDX)  vtimer_start_fcn((T), (IDX), #IDX)
#define vtimer_switch(T, IDX) do {          \
    vtimer_update_last((T));                \
    vtimer_start_fcn((T), (IDX), #IDX);     \
} while (0)

static BITOPS_NOWARN
void vtimer_start_fcn (vtimer_t *t, int idx, const char *name)
{
  if (idx < 0 || idx >= t->n_timers)
    return;
  
  btimer_update(&t->bt[idx]);
  t->last = idx;
  if (NULL != name)
    t->name[idx] = (char*)name;
}

static 
void vtimer_update (vtimer_t *t, int idx)
{
  if (idx < 0 || idx >= t->n_timers)
    return;

  double u = btimer_update(&t->bt[idx]);
  t->secs [idx] += u;
  t->secs2[idx] += u*u;
  t->n_obs[idx] += 1;
}

static BITOPS_NOWARN
void vtimer_update_last (vtimer_t *t)
{
  vtimer_update(t, t->last);
}

static BITOPS_NOWARN
void vtimer_report (vtimer_t *t, FILE *fp, const char *prefix)
{
  char timer_str[100] = {0};

  if (NULL == fp)      fp = stdout;
  if (NULL == prefix)  prefix = "";
  
  bool header_printed = false;
  for (int i = 0; i < t->n_timers; ++i) {
    if (t->secs[i] <= 0. || t->n_obs[i] < 1)
      continue;

    if (!header_printed) {
      fprintf(fp, "%s%-15s  %9s  %8s  %9s  %9s\n",
              prefix, "timer", "sum", "count", "average", "variance");
      header_printed = true;
    }

    if (NULL == t->name[i])
      snprintf(timer_str, sizeof(timer_str), "timer# %2d", i);
    
    double mean = t->secs[i]/t->n_obs[i];
    double var  = t->secs2[i]/t->n_obs[i] - mean*mean;
    
    if (t->n_obs[i] > 1)
      fprintf(fp, "%s%-15s  %9.3f  %8ld  %9.3f  %9.3f\n", prefix,
              (NULL == t->name[i]) ? timer_str : t->name[i],
              t->secs[i], t->n_obs[i], mean, (var > 0.) ? var : 0.);
    else
      fprintf(fp, "%s%-15s  %9.3f\n", prefix,
              (NULL == t->name[i]) ? timer_str : t->name[i],
              t->secs[i]);
  }
  fflush(fp);
}

//  End: SECTION 9

//                       SECTION 10:
//
// Functions which partition ranges of integers

enum bo_range_type {
  BO_RANGE_HALFOPEN = 0,
  BO_RANGE_CLOSED = 1
};

typedef struct {
  uint64_t start;
  uint64_t stop;
  enum bo_range_type type;
} bo_range_t;

#define BO_RANGE_EMPTY_HO ((bo_range_t) { .start = 0, .stop = 0, .type = BO_RANGE_HALFOPEN })
#define BO_RANGE_EMPTY_CL ((bo_range_t) { .start = 1, .stop = 0, .type = BO_RANGE_CLOSED   })

/**
 * Returns a well-defined empty interval of the specified type.
 */
static bo_range_t
bo_range_make_empty(enum bo_range_type type)
{
  switch (type) {
    case BO_RANGE_CLOSED:
      return BO_RANGE_EMPTY_CL;
      break;
        
    case BO_RANGE_HALFOPEN:
      return BO_RANGE_EMPTY_HO;
      break;

    default:  // invalid type
      return BO_RANGE_EMPTY_CL;
      break;
  }
}

/**
 * Returns true iff the interval is empty
 */
static bool
bo_range_is_empty(const bo_range_t r)
{
  switch (r.type) {
    case BO_RANGE_HALFOPEN:
      return (r.start >= r.stop);
      break;
      
    case BO_RANGE_CLOSED:
      return (r.start > r.stop);
      break;

    default:
      return true; // unknown type so treat as null
      break;
  }
}

/**
 * Converts any interval to one of closed type. Primary use case is internal to these functions.
 */
static bo_range_t
bo_range_to_closed(const bo_range_t r)
{
  if (bo_range_is_empty(r)) {
    return BO_RANGE_EMPTY_CL;
  }
  
  switch (r.type) {
    case BO_RANGE_CLOSED:
      return r;
      break;
        
    case BO_RANGE_HALFOPEN:
      return (bo_range_t) { .start = r.start, .stop = r.stop - 1, .type = BO_RANGE_CLOSED };
      break;

    default:  // invalid type
      return BO_RANGE_EMPTY_CL;
      break;
  }  
}

/**
 * Split the specified interval evenly into size sub-intervals returning the one specified by
 * id. The type of interval returned is identical to the type given as input (BO_RANGE_HALFOPEN or
 * BO_RANGE_CLOSED).  If the interval cannot be split evenly (i.e. r values left over) then then
 * initial r intervals (0 <= id < r) will each have 1 additional value assigned. 
 *
 * @param r     The range to split (i.e. partition)
 * @param id    Identifier, in range [0,size), specifying the desired sub-interval to return
 * @param size  The total number of sub-intervals to create, one per id
 * @param type  specifies if the interval is closed or half-open
 *
 * @return The bo_range_t struct is the new sub-interval
 */
static bo_range_t
bo_range_split(const bo_range_t r, uint64_t id, uint64_t size)
{
  if (size <= 0 || id >= size || bo_range_is_empty(r)) {
    // return appropriate null interval
    return bo_range_make_empty(r.type);
  }

  if (1 == size) {  // handle split by '1' case cleanly
    return r;
    // means that largest interval returned in code below has size <= 2^63
  }
  
  uint64_t each;   // interval count div size
  uint64_t extra;  // interval count mod size
  {
    // we'll deal with everything with closed/inclusive representation,
    // (since it includes every half-open interval as a subset)
    const bo_range_t c = bo_range_to_closed(r);
    
    const uint64_t count = 1 + c.stop - c.start;
    if (0 == count) {  // overflow, implies interval was [0,2^64-1]
      each = (c.stop - c.start) / size;  // an estimate
    }
    else {
      each  = count / size;  // precise
    }
    extra = count - each * size;
    while (extra >= size) {  // if necessary, correct the estimate
      ++each; 
      extra = count - each * size;
    }
  }

  // create a new (half open) range:
  bo_range_t ho = { };
  ho.start  = r.start;
  ho.start += id * each + ((id < extra) ? id : extra);
  ho.stop   = ho.start;
  ho.stop  += each + ((id < extra) ? 1 : 0);
  // if the new interval is null (e.g. could happen when size > interval count)
  // then return appropriately typed null interval
  if (bo_range_is_empty(ho)) {
    return bo_range_make_empty(r.type);
  }

  switch (r.type) {
    case BO_RANGE_CLOSED:
      return bo_range_to_closed(ho);      
      break;
        
    case BO_RANGE_HALFOPEN:
      return ho;
      break;

    default:  // invalid type
      return bo_range_make_empty(r.type);
      break;
  }  
}

/**
 * Split the interval [start, stop) or [start, stop] evenly into size parts, returning the one
 * specified by id.  The type of interval returned is identical to the type given as input
 * (BO_RANGE_HALFOPEN or BO_RANGE_CLOSED). If the interval cannot be split evenly (i.e. r values
 * left over) then then initial r intervals (0 <= id < r) will each have 1 additional value
 * assigned. 
 *
 * @param start   First value of interval to split into size segments
 * @param stop    End of interval to split into size segments
 * @param type    Specifies if the interval is closed or half-open
 *                  closed -> [start, stop]    half-open -> [start, stop)
 * @param id      Identifier, in range [0,size), specifying the desired sub-interval to return
 * @param size    The total number of sub-intervals to create, one per id
 *
 * @return The bo_range_t struct is the new sub-interval
 */
static BITOPS_NOWARN bo_range_t
bo_range_compute(uint64_t start, uint64_t stop, enum bo_range_type type,
                 uint64_t id, uint64_t size)
{
  const bo_range_t r = { .start = start, .stop = stop, .type = type };
  return bo_range_split(r, id, size);
}

//  End: SECTION 10
