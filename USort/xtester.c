// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Tests usortx() on both uniform and nonuniform data.
// Supply a seed (as the first argument) to increase verbosity.


#include <stdbool.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "bitops.h"
#include "usort.h"

// Functions for reading and directives for writing 64-bit integers
#ifdef LONGIS32
#define STRTOINT64 strtoll
#define STRTOUINT64 strtoull
#define D "lld"
#define X "llx"
#else
#define STRTOINT64 strtol
#define STRTOUINT64 strtoul
#define D "ld"
#define X "lx"
#endif

// Fills an array with pseudorandom bits
static uint64
scribble(int64 n, int64 stride, uint64 *x, uint64 seed) {
  int64 i, j;
  uint64 sr = seed;
#define MULT UI64(0x5851F42D4C957F2D)
#define FEED UI64(0x6000000000000001)
  for (i = j = 0; i < n; i++, j+=stride) {
    seed = MULT * (seed + 1);
    sr = (sr << 1) | (_popcnt(sr & FEED) & 1);
    x[j] = seed ^ sr;
  }
  return seed;
}

// Computes a checksum of the array x[] of n z-byte items.
// Uses only the first 32 or 64 bits of each item.
static uint64
checksum(int64 n, uint64* x, size_t z) {
  uint64 sum = 0;
  int64 i, w;
  if (z & 4) {
    uint32* y = (uint32*)x;
    w = z >> 2;
    for (i = 0; i < n*w; i += w)
      sum += y[i];
  }
  else {
    w = z >> 3;
    for (i = 0; i < n*w; i += w)
      sum += x[i];
  }
  return sum;
}

// Checks whether an array x[] of n z-byte items is sorted under a mask.
// If z is an odd multiple of 8 (resp. 4), then each item should
// comprise w identical 64-bit (resp. 32-bit) words.
static int64
notsorted(int64 n, uint64 *x, size_t z, uint64 mask) {
  int64 i, j, w;
  if (z & 4) {
    uint32* y = (uint32*)x;
    w = z >> 2;
    for (i = w; i < n*w; i+=w)
      if ((y[i-w] & mask) > (y[i] & mask))
        return i;
    for (i = 0; i < n*w; i+=w)
      for (j = 1; j < w; j++)
        if (y[i+j] != y[i])
          return i+j;
  }
  else {
    w = z >> 3;
    for (i = w; i < n*w; i+=w)
      if ((x[i-w] & mask) > (x[i] & mask))
        return i;
    for (i = 0; i < n*w; i+=w)
      for (j = 1; j < w; j++)
        if (x[i+j] != x[i])
          return i+j;
  }
  return 0;
}

// Describe the sorting failure at position j of array x
static void
complain(uint64* x, size_t z, int64 j)
{
  if (z & 4) {
    int w = z >> 2;
    uint32* xx = (uint32*)x;
    if (j % w == 0) {
      printf("usortx failed to put halfword keys in order!\n");
      printf("xx[%"D"] = %.8"X"\n", j-w, (uint64)xx[j-w]);
      printf("xx[%"D"] = %.8"X"\n", j, (uint64)xx[j]);
    }
    else {
      printf("usortx fragmented a %d-halfword item!\n", w);
      printf("x[%"D"] = %.8"X"\n", j-1, (uint64)xx[j-1]);
      printf("x[%"D"] = %.8"X"\n", j, (uint64)xx[j]);
    }
  }
  else {
    int w = z >> 3;
    if (j % w == 0) {
      printf("usortx failed to put fullword keys in order!\n");
      printf("x[%"D"] = %.16"X"\n", j-w, x[j-w]);
      printf("x[%"D"] = %.16"X"\n", j, x[j]);
    }
    else {
      printf("usortx fragmented a %d-word item!\n", w);
      printf("x[%"D"] = %.16"X"\n", j-1, x[j-1]);
      printf("x[%"D"] = %.16"X"\n", j, x[j]);
    }
  }
}


#define NTEST 8000
#define ORDER(a,b) if(a>b){t=a;a=b;b=t;}
// Runs NTEST tests of USORT on pseudorandom data
int
main(int argc, char *argv[]) {
  const int sizes[16] = {4,4,12,12,8,8,8,16,16,16,24,24,24,32,32,32};
  int64 a, b, c, i, j, k, m, n, s, ss, t, w;
  int64 lb, ub, nn, ww, test;
  uint64 before, after, junk, mask, seed, stuff[5], *x, *y, *xcopy;
  size_t z;
  bool kill;
  bool verbose;

  verbose = (argc > 1);
  seed = (argc > 1) ? STRTOUINT64(argv[1],NULL,16) : 1;
  printf("xtester: initial seed = %"X"\n", seed);

  for (test = 0; test < NTEST; test++) {
    if (verbose)
      printf("seed = %"X"\n", seed);
    /* CHOOSE PROBLEM PARAMETERS PSEUDORANDOMLY */
    seed = scribble(5L, 1, stuff, seed);
    junk = stuff[0];
    // data size is random from 4 bits to 22 bits
    s = 4 + (junk % 19);
    n = (junk >> 64-s) + 1;
    // radix is no longer variable
    // r = 3 + ((junk >> 5) % 6);
    // lower and upper bounds are 6-bit random numbers;
    // upper bound is no longer used
    lb = (junk >> 8) & 63;
    ub = (junk >> 14) & 63;
    ORDER(lb,ub);
    mask = (stuff[1] | stuff[2] | stuff[3] | stuff[4]) << lb;
    if (mask == 0)
      continue;
    // choose one bit to nail down, below upper bound
    b = (junk >> 20) & 63;
    c = (junk >> 26) & 1;
    // choose number of words per item (1/2,1,3/2,2,3,4)
    z = sizes[(junk >> 27) & 15];
    if (z & 4) {
      mask >>= 32;
      lb = (lb > 32 ? lb-32 : 0);
      // treat two w-halfword items as one ww-word item
      // for allocation, initializaiton, etc.
      w = z >> 2;
      n = (n + w - 1) / w;
      nn = (n+1)/2;
      ww = w;
    } else {
      w = z >> 3;
      n = (n + w - 1) / w;
      nn = n; ww = w;
    }
    // decide how much scratch space to use
    ss = I64(1) << ((junk >> 31) % (s + 5));
    // compute amount to right-shift index bits
    a = (lb < s) ? s-lb : 0;
    m = (UI64(1) << s-a) - 1;
    // decide whether we can test killsort
    j = _leadz(mask);
    kill = !(mask >> b & 1) &&
      _leadz(mask ^ (~UI64(0) >> j)) - j >= 63 - _leadz(n);

    /* GENERATE PSEUDORANDOM DATA */
    x = malloc(nn * ww * sizeof(uint64));
    xcopy = kill ? malloc(nn * ww * sizeof(uint64)) : NULL;
    if (x == NULL || (kill && xcopy == NULL)) {
      printf("unable to allocate %"D" words\n", nn * ww);
      exit(1);
    }
    seed = scribble(nn, ww, x, seed);
    for (j = 0; j < nn * ww; j += ww) {
      // clobber one bit to allow nonuniformity
      t = (x[j] &~ (UI64(1) << b)) | (c << b);
      // add index to help test stability
      t = (t & ~m) | (j >> a);
      if (z != 12)
        for (k = 0; k < ww; k++)
          x[j+k] = t;
      else {
        uint64 tt = (uint64)t >> 32;
        t &= _maskr(32);
        x[j+0] = (t << 32) | t;
        x[j+1] = (tt << 32 * m64_little_endian()) |
                  (t << 32 * m64_big_endian());
        x[j+2] = (tt << 32) | tt;
      }
    }
    if (kill)
      memcpy(xcopy, x, nn * ww * sizeof(uint64));

    /* ALLOCATE SCRATCH SPACE */
    if (ss >= 4) {
      y = malloc(ss);
      if (y == NULL) {
        printf("unable to allocate %"D" words\n", ss);
        exit(1);
      }
    } else {
      y = NULL;
      ss = 0;
    }

    /* CALL USORT AND TEST THE RESULT */
    before = checksum(n, x, z);
    if (verbose) {
      printf("usortx(x,n=%"D",m=%.16"X",z=%"D"), s=%"D", x<%"D">=%"D", ",
             n, mask, (int64)z, s, b, c);
      if (y != NULL)
        printf("space=%"D"\n", ss);
      else
        printf("space=*\n");
    }

    bool modern_ok = !(z & 7);
    if (modern_ok) {
      int64_t rv;
      uint64_t bigmask[4] = { mask, 0, 0, 0 };
      usort_t* sorter;
      rv = usort_create(n, z, bigmask, ss, USORT_UNIFORM, &sorter);
      if (rv < 0) {
        printf("usort_create failed: %s\n", usort_error_string(rv));
        exit(1);
      }
      rv = usort_sort(sorter, n, x, y);
      if (rv < 0) {
        printf("usort_sort failed: %s\n", usort_error_string(rv));
        exit(1);
      }
      usort_destroy(sorter);
    }
    else {
      int64 need = 0;
      if (y != NULL)
        need = usortx(NULL, n, z, mask, y, ss, USORT_UNIFORM);
      j = usortx(x, n, z, mask, y, ss, USORT_UNIFORM);
      if (j < 0) {
        printf("usortx failed with error code %"D"\n", j);
        exit(1);
      } else if (j > 0 && (y == NULL || ss >= need)) {
        printf("usortx failed to sort stably\n");
        if (y != NULL)
          printf("needed %"D" bytes and had %"D"\n", need, ss);
        exit(1);
      }
    }

    m = (!(z & 4) && j == 0 ? m : 0) | mask;
    j = notsorted(n, x, z, m);
    if (j != 0)
      complain(x, z, j);
    after = checksum(n, x, z);
    if (before != after) {
      printf("usort changed the checksum!\n");
      exit(1);
    }
    if (j != 0)
      exit(1);

    // If possible, test killsort
    if (kill) {
      int64 nleft = usortx(xcopy, n, z, mask, y, ss,
                           USORT_UNIFORM | USORT_KILLUNIQUES);
      if (verbose)
        printf("killsort kept %"D" (%.2f%%)\n", nleft, 100 * nleft / (double)n);
      if (j != 0) {
        complain(xcopy, w, j);
        exit(1);
      }
      // check that all duplicates have survived
      if (!(z & 4))
        for (i = j = 0; i < n*w; i+=w)
          if ((i > 0 && (x[i] & mask) == (x[i-w] & mask)) ||
              (i < n-1 && (x[i] & mask) == (x[i+w] & mask))) {
            // back up to the first possible match, then search forward
            while (j > 0 && (xcopy[j-w] & mask) == (xcopy[j] & mask))
              j -= w;
            while (j < nleft*w && xcopy[j] != x[i])
              j += w;
            if (j >= nleft*w) {
              printf("item at word #%"D" was lost!\n", i);
              exit(1);
            }
          }
    }

    /* RELEASE MEMORY */
    if (y != NULL) free(y);
    if (kill) free(xcopy);
    free(x);
  }
  printf("xtester: usortx passed %d tests\n", NTEST);
  return 0;
}
