// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include <stdint.h>
#if __MACH__
#include <sys/time.h>
#else
#include <time.h>
#endif

static uint64_t
now_nsec(void)
{
#if __MACH__
  struct timeval tv;
  gettimeofday(&tv, NULL);
  return UINT64_C(1000000000) * tv.tv_sec + UINT64_C(1000) * tv.tv_usec;
#else
  struct timespec tp;
  clock_gettime(CLOCK_MONOTONIC, &tp);
  return UINT64_C(1000000000) * tp.tv_sec + tp.tv_nsec;
#endif
}
