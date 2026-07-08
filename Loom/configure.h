// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#ifndef LOOM_CONFIGURE_H
#define LOOM_CONFIGURE_H

#include <stddef.h>
#include <stdlib.h>

#if HAVE_CONFIG_H
#include "config.h"
#endif

#if HAVE_JEMALLOC_H

#include <jemalloc/jemalloc.h>
#define loom_malloc je_malloc
#define loom_realloc je_realloc
#define loom_posix_memalign je_posix_memalign
#define loom_free je_free
#define loom_aligned_alloc(SIZE) je_aligned_alloc(L1D_LINESIZE, SIZE)

#else

#define loom_malloc malloc
#define loom_realloc realloc
#define loom_posix_memalign posix_memalign
#define loom_free free

static inline void*
loom_aligned_alloc(size_t size)
{
  void* ptr = NULL;
  int err = loom_posix_memalign(&ptr, L1D_LINESIZE, size);
  return err ? NULL : ptr;
}

#endif

#endif
