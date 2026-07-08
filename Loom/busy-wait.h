// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#ifndef LOOM_BUSY_WAIT_H
#define LOOM_BUSY_WAIT_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <time.h>

#if __x86_64__
#define PAUSE() asm volatile ("pause")
#elif __aarch64__
#define PAUSE() asm volatile ("yield")
#else
#define PAUSE()
#endif

#define KEEP_BUSY_WHILE(COND,ACTION)                    \
  do {                                                  \
    for (uint64_t _loop = 0; (COND); _loop++) {         \
      if (ACTION) {                                     \
        _loop = 0;                                      \
        continue;                                       \
      }                                                 \
      PAUSE();                                          \
      if (_loop >= 50000) {                             \
        struct timespec _nap = { .tv_nsec = 50000 };    \
        nanosleep(&_nap, NULL);                         \
      }                                                 \
    }                                                   \
  } while (0)

#define BUSY_WAIT_UNTIL(COND) KEEP_BUSY_WHILE(!(COND),false)

#endif
