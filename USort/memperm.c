// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Implements data movement functions for in-place sorting.


#include <assert.h>
#include <inttypes.h>
#include <stdbool.h>
#include <string.h>

#include "memperm.h"
#define SWAP(a,b,c) (c = a, a = b, b = c)
#define LG_UNIT 3
typedef uint64_t memunit_t;
typedef struct { uint32_t y[3]; } data96_t;
typedef struct { uint64_t x[2]; } data128_t;
typedef struct { uint64_t x[3]; } data192_t;

static inline bool
usort_aligned_lax(void* p, size_t s)
{ return (7 & s-1 & ~s & (intptr_t)p) == 0; }


static inline void
memswap(char* p, char* q, size_t s)
{
  switch (s) {
#defcases (Size,Type) = (1,uint8_t),(2,uint16_t),(4,uint32_t),(8,uint64_t),(12,data96_t),(16,data128_t),(24,data192_t)
  case Size: { Type t; SWAP(*(Type*)p,*(Type*)q,t); return; }
#endcases
  default:
    {
      char t[s];
      memcpy(t, p, s);
      memcpy(p, q, s);
      memcpy(q, t, s);
      return;
    }
  }
}

static inline void
memcycle(char* ptr[], int64_t k, size_t s)
{
  int64_t j;
  switch (s) {
#defcases (Size,Type) = (1,uint8_t),(2,uint16_t),(4,uint32_t),(8,uint64_t),(12,data96_t),(16,data128_t),(24,data192_t)
  case Size:
    {
      Type t, *p, *q;
      for (j = k-1, q = &t; j >= 0; j--)
        p = (Type*)ptr[j], *q = *p, q = p;
      *q = t;
      return;
    }
#endcases
  default:
    {
      char t[s];
      memcpy(t, ptr[k-1], s);
      for (j = k-2; j >= 0; j--)
        memcpy(ptr[j+1], ptr[j], s);
      memcpy(ptr[0], t, s);
      return;
    }
  }
}

void
usort_swap_memory(char* p, char* q, int64_t n, size_t s)
{
  assert(usort_aligned_lax(p, s));
  assert(usort_aligned_lax(q, s));
  assert(q-p >= n*s || p-q >= n*s);

  size_t l = s * (n-1);
  size_t m = (s-1 & ~s) + 1;
  while (n > 0 && m < (size_t)1 << LG_UNIT) {
    bool p_is_offcut = ((intptr_t)p & m) != 0;
    bool q_is_offcut = ((intptr_t)q & m) != 0;
    if (p_is_offcut | q_is_offcut) {
      char* pp = p + (p_is_offcut ? 0 : l);
      char* qq = q + (q_is_offcut ? 0 : l);
      memswap(pp, qq, s);
      p += p_is_offcut ? s : 0;
      q += q_is_offcut ? s : 0;
      n--;
      l -= s;
    }
    if (n & 1) {
      memswap(p+l, q+l, s);
      n--;
      l -= s;
    }
    l -= s;
    s += s;
    m += m;
    n >>= 1;
  }

  if (n > 0) {
    // Change n to be the number of units
    n *= (s >> LG_UNIT);
    assert(sizeof(memunit_t) == 1<<LG_UNIT);
    memunit_t* restrict pp = (memunit_t*) p;
    memunit_t* restrict qq = (memunit_t*) q;
    memunit_t t;
    for (int64_t i = 0; i < n; i++, pp++, qq++)
      SWAP(*pp, *qq, t);
  }
}

void
usort_cycle_memory(char* cycle[], int64_t k, int64_t n, size_t s)
{
  int64_t i, j;
#ifndef NDEBUG
  assert(k >= 2);
  for (j = 0; j < k; j++)
    assert((7 & s-1 & ~s & (intptr_t)cycle[j]) == 0);
  for (i = 0; i < k-1; i++)
    for (j = i+1; j < k; j++)
      assert(cycle[j]-cycle[i] >= n*s || cycle[i]-cycle[j] >= n*s);
#endif

  {
    char* ptr[k];
    size_t l = s * (n-1);
    size_t m = (s-1 & ~s) + 1;
    while (n > 0 && m < (size_t)1 << LG_UNIT) {
      for (j = 0; j < k; j++) {
        bool offcut = ((intptr_t)cycle[j] & m) != 0;
        ptr[j] = cycle[j] + (offcut ? 0 : l);
        cycle[j] += (offcut ? s : 0);
      }
      memcycle(ptr, k, s);
      n--;
      l -= s;
    }
    if (n & 1) {
      for (j = 0; j < k; j++)
        ptr[j] = cycle[j] + l;
      memcycle(ptr, k, s);
      n--;
      l -= s;
    }
    l -= s;
    s += s;
    m += m;
    n >>= 1;
  }

  if (n > 0) {
    // Change n to be the number of units
    n *= (s >> LG_UNIT);
    memunit_t* restrict p_unit[k];
    for (j = 0; j < k; j++)
      p_unit[j] = (memunit_t*) cycle[j];
#cases k = 3, 4, k
    for (i = 0; i < n; i++) {
      memunit_t t = *(p_unit[k-1]);
      for (j = k-2; j >= 0; j--)
        *(p_unit[j+1]++) = *(p_unit[j]);
      *(p_unit[0]++) = t;
    }
#endcases
  }
}
