#pragma once

#include <math.h>
#include <bitops.h>

#define XORS_MAX(A,B)  (((A)>(B))?(A):(B))
#define XORS_MIN(A,B)  (((A)<(B))?(A):(B))

// eliminates GCC unused warnings:
#ifdef __GNUC__
#define XORSPP_NOWARN __attribute__ ((unused))
#else
#define XORSPP_NOWARN
#endif

typedef struct {
  uint64_t state[2];
} xors_t;

// step only, no return value
static inline
void xors_step (xors_t *rd)
{
  uint64_t x0 = rd->state[0];
  uint64_t x1 = rd->state[1];
  uint64_t x2;

  rd->state[0] = x1;
  x0 ^= x0 << 23;
  x2  = x0 ^ (x0 >> 17) ^ x1 ^ (x1 >> 26);
  rd->state[1] = x2;
}

#if 0  // basic version
static XORSPP_NOWARN
inline uint64_t xorsp (xors_t *rd)
{
  xors_step(rd);

  uint64_t x1 = rd->state[0];
  uint64_t x2 = rd->state[1];

  return x1 + x2;
}
#endif

// improved
static XORSPP_NOWARN
inline uint64_t xorspp (xors_t *rd)
{
  xors_step(rd);

  uint64_t x1 = rd->state[0];
  uint64_t x2 = rd->state[1];

  return x1 + x2 + (x1 < x2);
}

// best
static XORSPP_NOWARN
inline uint64_t xorspp2 (xors_t *rd)
{
  xors_step(rd);
  xors_step(rd);

  uint64_t x1 = rd->state[0];
  uint64_t x2 = rd->state[1];

  return x1 + x2 + (x1 < x2);
}

// experimental
static XORSPP_NOWARN
inline uint64_t xorsppx (xors_t *rd)
{
  uint64_t ret;

  xors_step(rd);
  ret  = rd->state[0] + rd->state[1];
  ret &= _maskl(32);

  xors_step(rd);
  ret |= (rd->state[0] + rd->state[1]) >> 32;

  return ret;
}

// returns double in [0,1)
static XORSPP_NOWARN
inline double dxorspp (xors_t *rd)
{
  uint64_t x = xorspp(rd);
  x >>= 11;  // prefer HO bits
  return 0x1.0p-53 * x;  // C99 hexadecimal floating-point
}

// returns double in [0,1)
static XORSPP_NOWARN
inline double dxorspp2 (xors_t *rd)
{
  uint64_t x = xorspp2(rd);
  x >>= 11;  // prefer HO bits
  return 0x1.0p-53 * x;  // C99 hexadecimal floating-point
}

static XORSPP_NOWARN
inline double dxorspp_robust (xors_t *rd)
{
  int exponent = -(int)_trailz(xorspp2(rd));
  uint64_t mantissa = _dshiftr(1, xorspp2(rd), 12);
  return ldexp(mantissa, exponent - 53);
}

// raw initialization (expert use only)
static XORSPP_NOWARN
xors_t xors_init_raw (uint64_t seed0, uint64_t seed1)
{
  xors_t rd;
  rd.state[0] = seed0;
  rd.state[1] = seed1;

  return rd;
}

// the recommended initialization, includes mixed mode init and short run up
static XORSPP_NOWARN
xors_t xors_init (uint64_t seed0, uint64_t seed1)
{
  seed0 = seed0 * UINT64_C(0xead4d99ec8109b15) ^ UINT64_C(0x913ea5966b7e1660);
  seed1 = seed1 * UINT64_C(0x4ba07a8f33a15367) ^ UINT64_C(0x124d3a127ef7938c);

  // must avoid 0,0 (== fixed point)
  if (0 == seed0 && 0 == seed1)
    seed0 = 1;

  xors_t rd;
  rd.state[0] = seed0;
  rd.state[1] = seed1;

  static const int runup_amt = 8;
  for (int i = 0; i < runup_amt; i++)
    xorspp(&rd);

  return rd;
}

static XORSPP_NOWARN
xors_t xors_init_system (uint64_t return_seeds[2])
{
  uint64_t seed[2] = {0};

  if (rand_get_system(&seed[0], 2, rand_default) < 0)
    abort();  // ERROR: couldn't seed

  if (NULL != return_seeds) {
    return_seeds[0] = seed[0];
    return_seeds[1] = seed[1];
  }

  return xors_init(seed[0], seed[1]);
}

// This function steps the state using a motion matrix.
static
void xors_matrix_step (xors_t *rd, uint64_t matrix[2][128])
{
  uint64_t new_state[2] = {0};

  for (int i = 0; i < 2; i++) {
    for (int j = 0; j < 64; j++) {
      uint64_t temp = (matrix[0][i*64+j] & rd->state[0]) ^ (matrix[1][i*64+j] & rd->state[1]);
      new_state[i] |= _poppar(temp) << (63-j);
    }
  }

  rd->state[0] = new_state[0];
  rd->state[1] = new_state[1];
}

#define XORS_TILTM(A,B,S,M) {                   \
    uint64_t z = ((A) ^ ((B) >> (S))) & (M);    \
    (A) ^= z;  (B) ^= (z << (S));               \
  }

static
void xors_tilt (uint64_t *p)
{
  uint64_t tmp[64];

  // two-pass out-of-place tilt; out-of-place allows
  // for stride-1 writes; each out-of-place pass is
  // composed of three tilts in registers

  for (uint64_t *q = &tmp[0]; q < &tmp[64]; p++, q+=8) {
    static const uint64_t m3 = UINT64_C(0x00ff00ff00ff00ff);
    static const uint64_t m4 = UINT64_C(0x0000ffff0000ffff);
    static const uint64_t m5 = UINT64_C(0x00000000ffffffff);

    uint64_t a, b, c, d, e, f, g, h;

    a = p[ 0];  b = p[ 8];  XORS_TILTM(a,b, 8,m3);
    c = p[16];  d = p[24];  XORS_TILTM(c,d, 8,m3);
    XORS_TILTM(a,c,16,m4);  XORS_TILTM(b,d,16,m4);

    e = p[32];  f = p[40];  XORS_TILTM(e,f, 8,m3);
    g = p[48];  h = p[56];  XORS_TILTM(g,h, 8,m3);
    XORS_TILTM(e,g,16,m4);  XORS_TILTM(f,h,16,m4);

    XORS_TILTM(a,e,32,m5);  XORS_TILTM(b,f,32,m5);
    XORS_TILTM(c,g,32,m5);  XORS_TILTM(d,h,32,m5);
    q[0] = a;  q[1] = b;  q[2] = c;  q[3] = d;
    q[4] = e;  q[5] = f;  q[6] = g;  q[7] = h;
  }
  // reset pointer
  p-=8;

  for (uint64_t *q = &tmp[0]; q < &tmp[8]; p+=8, q++) {
    static const uint64_t m0 = UINT64_C(0x5555555555555555);
    static const uint64_t m1 = UINT64_C(0x3333333333333333);
    static const uint64_t m2 = UINT64_C(0x0f0f0f0f0f0f0f0f);

    uint64_t a, b, c, d, e, f, g, h;

    a = q[ 0];  b = q[ 8];  XORS_TILTM(a,b,1,m0);
    c = q[16];  d = q[24];  XORS_TILTM(c,d,1,m0);
    XORS_TILTM(a,c,2,m1);   XORS_TILTM(b,d,2,m1);

    e = q[32];  f = q[40];  XORS_TILTM(e,f,1,m0);
    g = q[48];  h = q[56];  XORS_TILTM(g,h,1,m0);
    XORS_TILTM(e,g,2,m1);   XORS_TILTM(f,h,2,m1);

    XORS_TILTM(a,e,4,m2);   XORS_TILTM(b,f,4,m2);
    XORS_TILTM(c,g,4,m2);   XORS_TILTM(d,h,4,m2);
    p[0] = a;  p[1] = b;  p[2] = c;  p[3] = d;
    p[4] = e;  p[5] = f;  p[6] = g;  p[7] = h;
  }
}

// This will giant step the rng state with a matrix square and matrix multiply routine.
static
void xors_giant_step (xors_t *rd, uint64_t step_lo, uint64_t step_hi)
{
  static const uint64_t motion_matrix[2][128] = {
    // The stepping rule is x2 = x0 ^ (x0<<23) ^ ((x0^(x0<<23))>>17) ^ x1 ^ (x1>>26).
    // This block is how the old x0 affects the new x0. It doesn't, so this is all 0.
    {UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000),
     UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000),
     UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000),
     UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000),
     UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000),
     UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000),
     UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000),
     UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000),
     UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000),
     UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000),
     UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000),
     UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000),
     UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000),
     UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000),
     UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000),
     UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000), UINT64_C(0x0000000000000000),
     // This block is how the old x0 affects the new x1. x0^(x0<<23)^((x0^(x0<<23))>>17)
     UINT64_C(0x8000010000000000), UINT64_C(0x4000008000000000), UINT64_C(0x2000004000000000), UINT64_C(0x1000002000000000),
     UINT64_C(0x0800001000000000), UINT64_C(0x0400000800000000), UINT64_C(0x0200000400000000), UINT64_C(0x0100000200000000),
     UINT64_C(0x0080000100000000), UINT64_C(0x0040000080000000), UINT64_C(0x0020000040000000), UINT64_C(0x0010000020000000),
     UINT64_C(0x0008000010000000), UINT64_C(0x0004000008000000), UINT64_C(0x0002000004000000), UINT64_C(0x0001000002000000),
     UINT64_C(0x0000800001000000), UINT64_C(0x8000410000800000), UINT64_C(0x4000208000400000), UINT64_C(0x2000104000200000),
     UINT64_C(0x1000082000100000), UINT64_C(0x0800041000080000), UINT64_C(0x0400020800040000), UINT64_C(0x0200010400020000),
     UINT64_C(0x0100008200010000), UINT64_C(0x0080004100008000), UINT64_C(0x0040002080004000), UINT64_C(0x0020001040002000),
     UINT64_C(0x0010000820001000), UINT64_C(0x0008000410000800), UINT64_C(0x0004000208000400), UINT64_C(0x0002000104000200),
     UINT64_C(0x0001000082000100), UINT64_C(0x0000800041000080), UINT64_C(0x0000400020800040), UINT64_C(0x0000200010400020),
     UINT64_C(0x0000100008200010), UINT64_C(0x0000080004100008), UINT64_C(0x0000040002080004), UINT64_C(0x0000020001040002),
     UINT64_C(0x0000010000820001), UINT64_C(0x0000008000410000), UINT64_C(0x0000004000208000), UINT64_C(0x0000002000104000),
     UINT64_C(0x0000001000082000), UINT64_C(0x0000000800041000), UINT64_C(0x0000000400020800), UINT64_C(0x0000000200010400),
     UINT64_C(0x0000000100008200), UINT64_C(0x0000000080004100), UINT64_C(0x0000000040002080), UINT64_C(0x0000000020001040),
     UINT64_C(0x0000000010000820), UINT64_C(0x0000000008000410), UINT64_C(0x0000000004000208), UINT64_C(0x0000000002000104),
     UINT64_C(0x0000000001000082), UINT64_C(0x0000000000800041), UINT64_C(0x0000000000400020), UINT64_C(0x0000000000200010),
     UINT64_C(0x0000000000100008), UINT64_C(0x0000000000080004), UINT64_C(0x0000000000040002), UINT64_C(0x0000000000020001)},
    // This block is how the old x1 affects the new x0. Identity because x1 becomes x0.
    {UINT64_C(0x8000000000000000), UINT64_C(0x4000000000000000), UINT64_C(0x2000000000000000), UINT64_C(0x1000000000000000),
     UINT64_C(0x0800000000000000), UINT64_C(0x0400000000000000), UINT64_C(0x0200000000000000), UINT64_C(0x0100000000000000),
     UINT64_C(0x0080000000000000), UINT64_C(0x0040000000000000), UINT64_C(0x0020000000000000), UINT64_C(0x0010000000000000),
     UINT64_C(0x0008000000000000), UINT64_C(0x0004000000000000), UINT64_C(0x0002000000000000), UINT64_C(0x0001000000000000),
     UINT64_C(0x0000800000000000), UINT64_C(0x0000400000000000), UINT64_C(0x0000200000000000), UINT64_C(0x0000100000000000),
     UINT64_C(0x0000080000000000), UINT64_C(0x0000040000000000), UINT64_C(0x0000020000000000), UINT64_C(0x0000010000000000),
     UINT64_C(0x0000008000000000), UINT64_C(0x0000004000000000), UINT64_C(0x0000002000000000), UINT64_C(0x0000001000000000),
     UINT64_C(0x0000000800000000), UINT64_C(0x0000000400000000), UINT64_C(0x0000000200000000), UINT64_C(0x0000000100000000),
     UINT64_C(0x0000000080000000), UINT64_C(0x0000000040000000), UINT64_C(0x0000000020000000), UINT64_C(0x0000000010000000),
     UINT64_C(0x0000000008000000), UINT64_C(0x0000000004000000), UINT64_C(0x0000000002000000), UINT64_C(0x0000000001000000),
     UINT64_C(0x0000000000800000), UINT64_C(0x0000000000400000), UINT64_C(0x0000000000200000), UINT64_C(0x0000000000100000),
     UINT64_C(0x0000000000080000), UINT64_C(0x0000000000040000), UINT64_C(0x0000000000020000), UINT64_C(0x0000000000010000),
     UINT64_C(0x0000000000008000), UINT64_C(0x0000000000004000), UINT64_C(0x0000000000002000), UINT64_C(0x0000000000001000),
     UINT64_C(0x0000000000000800), UINT64_C(0x0000000000000400), UINT64_C(0x0000000000000200), UINT64_C(0x0000000000000100),
     UINT64_C(0x0000000000000080), UINT64_C(0x0000000000000040), UINT64_C(0x0000000000000020), UINT64_C(0x0000000000000010),
     UINT64_C(0x0000000000000008), UINT64_C(0x0000000000000004), UINT64_C(0x0000000000000002), UINT64_C(0x0000000000000001),
     // This block is how the old x1 affects the new x1. x1^(x1>>26)
     UINT64_C(0x8000000000000000), UINT64_C(0x4000000000000000), UINT64_C(0x2000000000000000), UINT64_C(0x1000000000000000),
     UINT64_C(0x0800000000000000), UINT64_C(0x0400000000000000), UINT64_C(0x0200000000000000), UINT64_C(0x0100000000000000),
     UINT64_C(0x0080000000000000), UINT64_C(0x0040000000000000), UINT64_C(0x0020000000000000), UINT64_C(0x0010000000000000),
     UINT64_C(0x0008000000000000), UINT64_C(0x0004000000000000), UINT64_C(0x0002000000000000), UINT64_C(0x0001000000000000),
     UINT64_C(0x0000800000000000), UINT64_C(0x0000400000000000), UINT64_C(0x0000200000000000), UINT64_C(0x0000100000000000),
     UINT64_C(0x0000080000000000), UINT64_C(0x0000040000000000), UINT64_C(0x0000020000000000), UINT64_C(0x0000010000000000),
     UINT64_C(0x0000008000000000), UINT64_C(0x0000004000000000), UINT64_C(0x8000002000000000), UINT64_C(0x4000001000000000),
     UINT64_C(0x2000000800000000), UINT64_C(0x1000000400000000), UINT64_C(0x0800000200000000), UINT64_C(0x0400000100000000),
     UINT64_C(0x0200000080000000), UINT64_C(0x0100000040000000), UINT64_C(0x0080000020000000), UINT64_C(0x0040000010000000),
     UINT64_C(0x0020000008000000), UINT64_C(0x0010000004000000), UINT64_C(0x0008000002000000), UINT64_C(0x0004000001000000),
     UINT64_C(0x0002000000800000), UINT64_C(0x0001000000400000), UINT64_C(0x0000800000200000), UINT64_C(0x0000400000100000),
     UINT64_C(0x0000200000080000), UINT64_C(0x0000100000040000), UINT64_C(0x0000080000020000), UINT64_C(0x0000040000010000),
     UINT64_C(0x0000020000008000), UINT64_C(0x0000010000004000), UINT64_C(0x0000008000002000), UINT64_C(0x0000004000001000),
     UINT64_C(0x0000002000000800), UINT64_C(0x0000001000000400), UINT64_C(0x0000000800000200), UINT64_C(0x0000000400000100),
     UINT64_C(0x0000000200000080), UINT64_C(0x0000000100000040), UINT64_C(0x0000000080000020), UINT64_C(0x0000000040000010),
     UINT64_C(0x0000000020000008), UINT64_C(0x0000000010000004), UINT64_C(0x0000000008000002), UINT64_C(0x0000000004000001)}
  };

  uint64_t matrix[2][128];
  memcpy(matrix, motion_matrix, sizeof(matrix));

  //printf("  giant step of %ld steps\n", steps);
  while (step_lo | step_hi) {

    // Step the state if this is the correct matrix.
    if (step_lo & 1) {
      xors_matrix_step (rd, matrix);
    }

    // Update steps left to do for next round.
    step_lo >>= 1;
    step_lo  |= step_hi << 63;
    step_hi >>= 1;

    // Exit if we have finished all the steps.
    if (0 == (step_lo | step_hi)) {
      break;
    }

    // Square the matrix.

    // to do the multiply we need a copy of the matrix transposed
    uint64_t matrix_trans[2][128];
    memcpy(matrix_trans, matrix, sizeof(matrix_trans));

    // Transpose quadrants
    xors_tilt(&matrix_trans[0][ 0]);
    xors_tilt(&matrix_trans[0][64]);
    xors_tilt(&matrix_trans[1][ 0]);
    xors_tilt(&matrix_trans[1][64]);

    // Swap the top right and bottom left.
    for (int i = 0; i < 64; i++) {
      uint64_t temp = matrix_trans[0][64+i];
      matrix_trans[0][64+i] = matrix_trans[1][i];
      matrix_trans[1][i]    = temp;
    }

    // multiply by transposed matrix in order to compute the square
    uint64_t matrix_squared[2][128] = {{0}};
    for (int j = 0; j < 128; j++) {
      for (int i = 0; i < 128; i++) {
        uint64_t temp = (matrix[0][i] & matrix_trans[0][j]) ^ (matrix[1][i] & matrix_trans[1][j]);
        matrix_squared[j>>6][i] |= _poppar(temp) << (63 - (j & 0x3f));
      }
    }
    memcpy(matrix, matrix_squared, sizeof(matrix));
  }
}

#ifndef XORSPP_GIANT_STEP_THRESH  // we allow control of the value at compile-time, mainly for testing
#define XORSPP_GIANT_STEP_THRESH 400000uL  // break-point is around 400k (August, 2017)
#endif

// Note: 0-stepping not supported, treated as regular step by 1
static XORSPP_NOWARN
uint64_t xorspp_step_n (xors_t *rd, const uint64_t n)
{
  if (n) {
    if (n < XORSPP_GIANT_STEP_THRESH) {
      // Step regularly.
      for (uint64_t i = 0; i < n-1; i++)
        xors_step(rd);
    }
    else {
      // Step with a matrix exponentiation and multiply.
      xors_giant_step(rd, n-1, 0);
    }
  }

  return xorspp(rd);
}

static XORSPP_NOWARN
xors_t xors_init_parallel (uint64_t seed0, uint64_t seed1, uint64_t total_steps,
                           uint64_t my_proc, uint64_t procs,
                           uint64_t *my_index, uint64_t *my_steps)
{
  xors_t rd = xors_init(seed0, seed1);

  uint64_t steps_per_proc = (total_steps + procs-1) / procs;
  uint64_t index          = XORS_MIN(steps_per_proc * my_proc, total_steps);

  if (index >= 1)
    xorspp_step_n(&rd, index);

  if (NULL != my_index)  // optionally return position after seeding
    *my_index = index;
  if (NULL != my_steps)  // optionally return steps until we hit next proc (or end)
    *my_steps = XORS_MIN(steps_per_proc, total_steps - index);

  return rd;
}

// TODO:
// perhaps make a new parallel init call (xors_init_mpp?) that takes steps_per_proc rather than
// total_steps. The advantage is that we no longer have a divisibility interaction with total_steps
// and procs. This disadvantage is that (procs * steps_per_proc) might be >= 2^64. This could be
// solved in one of two ways:
// 1. use xors_giant_step which can step >= 2^64 steps ; we'd only want to use this when
//    steps is >= 2^64 (as it can be much slower for small step counts)
// 2. just printf and abort() if the value is >= 2^64, but this seems worse compared to #1.
