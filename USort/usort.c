// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Implements the legacy interface (using micro64.h for
// integer types!).  See the file "doc/usortx.pod" for API details.


#define DEBUG 0   // print debugging info?
#define WARN 0    // warn when data is not uniform?

#include <inttypes.h>
#include <stdbool.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "private.h"
#include "legacy.h"

#if ! DEBUG
# define NDEBUG 1
#endif
#include <assert.h>

// Timers and activities
#if ENABLE_PROFILING
# define ACTIMER_MODULE_NAME usort1
# include "actimer.h"
enum usort_activities {
  a_ipsort, a_qpart, a_rxpart, a_killuniq,
  a_firstcount, a_sortlast, a_sortcount, a_scatter,
  a_copy, a_repack, a_repacksort,
  a_overhead,
};
#else
# define actimer_start(T,S)
# define actimer_stop(T,S,W)
#endif

// Check the cache size and make a reasonable guess if not given
#ifdef CACHE_KB
# if CACHE_KB < 1
#  error "CACHE_KB must be a positive integer"
# endif
#else
# define CACHE_KB 1024
#endif

// Define prefetch and radix parameters, which are system-dependent.
// Note: we need prefetch to work on 4-byte aligned quantities.
#define LINE 8
#define SHORT I64(24)
#define MINHB 10
#define MAXHB 20
#define MAXR 9
#define MAXRX 7
#define NISORT_LGSIZE 1

// Define prestash, which was available on Alpha EV6/EV7
#if defined(__alpha) && defined(__DECC)
# define _prestash(p) asm("wh64 (%a0)", p)
# define PRESTASHING
#else
# define _prestash(p)
#endif

#if !defined(_rtc)
# define _rtc() 0
#endif

#define MASK (sizeof(uint64)*LINE-1)
#define ALINE(p) (uint64*)(((intptr_t)(p)+MASK) &~ MASK)
// Macro to test whether two arrays of n bytes overlap
#define OVERLAP(p,q,n) ((char*)(q)+(n)>(char*)(p) && (char*)(q)<(char*)(p)+(n))

#define DEFINE_MASK(MASK,S,M) \
  uint64_t MASK[(S)+7 >> 3]; \
  MASK[0] = (M); \
  for (size_t _i = 1; _i < ((S)+7 >> 3); _i++)  \
    MASK[_i] = 0

/* Directives for writing 64-bit integers */
#ifdef LONGIS32
# define D "lld"
# define U "llu"
# define X "llx"
#else
# define D "ld"
# define U "lu"
# define X "lx"
#endif


/*** PRELOADING OF CODELETS ***/

// This array is indexed by (size>>2), where 0 means generic
static struct {
  near_sort_f* nearsort;
  inplace_bipartition_f* bipart;
  radix_exchange_f* radex;
  cull_uniques_f* cull;
  divbymul_t recip;
} codelets[7];

// The array should therefore be accessed through this macro
#define CODELETS(S) codelets[(S)<=24 ? (S)>>2 : 0]

static void
select_codelets(void)
{
  usort_task_t* fake = calloc(1, sizeof(usort_task_t) + 4*sizeof(uint64_t));
  for (int64_t index = 0; index < 7; index++) {
    if (index == 5)
      continue;
    size_t s = (index > 0) ? 4 * index : 32;
    fake->flags = (index > 0) ? 0 : USORT_GENERIC;
    fake->n_items = 1;
    fake->s_item = s;
    fake->n_words = (s + 7) >> 3;
    fake->mask[0] = (s & 4) ? (BIGEND ? _maskl(32) : _maskr(32)) : ~UINT64_C(0);
    usort_bitfield_t field = { .low = 7 + 32 * ((s & 4) && BIGEND) };

    codelets[index].nearsort = usort_codelet_near_sort(fake, fake->mask);
    field.span = 1;
    codelets[index].bipart = usort_codelet_inplace_bipartition(fake, field);
    field.span = 6;
    codelets[index].radex = usort_codelet_radix_exchange(fake, field);
    field.span = 20;
    codelets[index].cull = usort_codelet_cull_uniques(fake, field);
    if (index > 0)
      _divbymul_prep(s, &codelets[index].recip);
  }
  free(fake);
}

static void
prepare_codelets(void)
{
#if HAVE_PTHREAD
  static pthread_once_t once = PTHREAD_ONCE_INIT;
  pthread_once(&once, &select_codelets);
#else
  static bool ready = false;
  if (!ready) {
    select_codelets();
    ready = true;
  }
#endif
}


/*** IN-PLACE SORTING METHODS ***/

// This function was formerly called firstcount().
static void
usort_count_field(void* x, int64 n, size_t s, int64 lb, int64 r, uint64 c[])
{
  uint64 m = (UI64(1) << r) - 1;
  int64 i;

  actimer_start(a_firstcount, 2);
  for (i = 0; i <= m; i++)
    c[i] = 0;
  if (s & 4) {
    uint32* xx = (uint32*)x;
    for (i = 0; i < n; i++, xx += s>>2)
      c[*xx>>lb & m]++;
  } else {
    uint64* xx = (uint64*)x;
#if defined(__INTEL_COMPILER)
#pragma prefetch xx
#pragma memref_control xx:l2:mem_latency
#endif
    for (i = 0; i < n; i++, xx += s>>3) {
#if !defined(__INTEL_COMPILER)
      _prefetch(xx + 4*LINE);
#endif
      c[*xx>>lb & m]++;
    }
  }
  actimer_stop(a_firstcount, 2, n);
}

// Performs in-place sorting under the mask m, efficiently if no element
// has to move very far; optionally moves results to z[], which may
// overlap x[]
static void
usort_legacy_nearsort(void* x, int64 n, size_t s, uint64 m, void* z)
{
#if DEBUG
  printf("IPSORT(x=%p,n=%"D",z=%"D",m=%"X")\n", x, n, (int64)z, m);
#endif
  actimer_start(a_ipsort, 2);
  DEFINE_MASK(mask, s, m);
  (*CODELETS(s).nearsort)(n, x, z, mask, s);
  actimer_stop(a_ipsort, 2, n);
}

// This function, without the have_counts parameter, was once called rxpart().
static void
usort_inplace_radix_exchange(void* x, int64 n, size_t s, int64 lb, int64 r, uint64 c[],
                             bool have_counts)
{
#if DEBUG
  printf("RXPART(x=%p,n=%"D",s=%"D",lb=%"D",r=%"D")\n",
         x, n, s, lb, r);
#endif
  if (r == 1 && s <= 24) {
    actimer_start(a_qpart, 2);
    int64 i = (n > 0) ? (*CODELETS(s).bipart)(n, x, lb, s) : 0;
    if (!have_counts)
      c[0] = i, c[1] = n-i;
    actimer_stop(a_qpart, 2, n);
  } else {
    if (!have_counts)
      usort_count_field(x, n, s, lb, r, c);
    actimer_start(a_rxpart, 2);
    usort_bitfield_t field = { .low = lb, .span = r };
    (*CODELETS(s).radex)(c, x, field, s);
    actimer_stop(a_rxpart, 2, n);
  }
}


/*** NUSORT: RADIX SORT FOR NON-UNIFORM DATA ***/

static void
usort_radix_pass_inner(int64 n, void* x0, void** a, int64 r, int64 lb, size_t s)
{
  uint64 m = (UI64(1) << r) - 1;
  int64 i, j;

  actimer_start(a_sortlast, 2);
  /* just sort without counting */
  if (s & 4) {
    uint32 h, *xx = (uint32*)x0, *yy;
    uint32 dd, w = s >> 2;
    switch (w) {
    case 1:
      for (i = 0; i < n; i++)
        { h = *(xx++); *((uint32**)a)[h>>lb & m]++ = h; }
      break;
    case 3:
      for (i = 0; i < n; i++, xx+=3) {
        dd = xx[0];
        j = dd>>lb & m; yy = a[j]; a[j] = yy+3;
        yy[0] = dd; yy[1] = xx[1]; yy[2] = xx[2];
      }
      break;
    default:
      for (i = 0; i < n; i++, xx+=w) {
        dd = xx[0];
        j = dd>>lb & m; yy = a[j]; a[j] = yy+w;
        yy[0] = dd;
        for (j = 1; j < w; j++)
          yy[j] = xx[j];
      }
      break;
    }
  } else {
    uint64 d;
    uint64 *x = (uint64*)x0, *y;
    int64 w = s >> 3;
    switch (w) {
    case 1:
      for (i = 0; i < n; i++)
        { d = *(x++); *((uint64**)a)[d>>lb & m]++ = d; }
      break;
    case 2:
      for (i = 0; i < n; i++, x+=2) {
        d = x[0];
        j = d>>lb & m; y = a[j]; a[j] = y+2;
        y[0] = d; y[1] = x[1];
      }
      break;
    case 3:
      for (i = 0; i < n; i++, x+=3) {
        d = x[0];
        j = d>>lb & m; y = a[j]; a[j] = y+3;
        y[0] = d; y[1] = x[1]; y[2] = x[2];
      }
      break;
    default:
      for (i = 0; i < n; i++, x+=w) {
        d = x[0];
        j = d>>lb & m; y = a[j]; a[j] = y+w;
        y[0] = d;
        for (j = 1; j < w; j++)
          y[j] = x[j];
      }
      break;
    }
  }
  actimer_stop(a_sortlast, 2, n);
}

// Sorts the items x0[0:n-1] into y0[0:n-1] by bit positions lb:lb+r-1,
// given counts c[0:2^r-1] of the number of items in each pocket.
// If newr > 0, also counts the items by bit positions lb+r:lb+r+newr-1,
// storing the counts in c[0:2^newr-1].  Uses the array ptr[0:2^(r+1)-1]
// as scratch space.  Optimized originally for the Alpha EV6.
static void
sortcount(int64 n, void* x0, void* y0, int64 r, int64 lb, int64 newr,
          uint64* c, void** ptr, size_t s)
{
#ifdef PRESTASHING
  uint64 bitbucket[2*LINE-1];
#endif
  void **a, **b;
  uint64 d, j, m, newm, pad;
  uint8* z = (uint8*)y0;
  int64 i;

  m = (UI64(1) << r) - 1;
  /* turn counters into pointers */
  a = ptr;
  b = a + (1<<r);
  pad = 16*LINE + (s > 8 ? (s+7)&~(size_t)7 : 0);
  for (j = 0; j <= m; j++) {
    d = s * c[j];
    a[j] = z;
    b[j] = z + (d > pad ? d - pad : 0);
    z += d;
  }

  if (newr == 0) {
    usort_radix_pass_inner(n, x0, a, r, lb, s);
    return;
  }

  /* sort and count new pockets */
  actimer_start(a_sortcount, 2);
  newm = (UI64(1) << newr) - 1;
  for (j = 0; j <= newm; j++)
    c[j] = 0;
  if (s & 4) {
    uint32 h, *xx = (uint32*)x0, *yy;
    if (s == 4) {
      for (i = 0; i < n-5; i+=6, xx+=6) {
        _prefetch(xx + 48);
        h = xx[0]; c[h>>(lb+r) & newm]++; *(((uint32**)a)[h>>lb & m]++) = h;
        h = xx[1]; c[h>>(lb+r) & newm]++; *(((uint32**)a)[h>>lb & m]++) = h;
        h = xx[2]; c[h>>(lb+r) & newm]++; *(((uint32**)a)[h>>lb & m]++) = h;
        h = xx[3]; c[h>>(lb+r) & newm]++; *(((uint32**)a)[h>>lb & m]++) = h;
        h = xx[4]; c[h>>(lb+r) & newm]++; *(((uint32**)a)[h>>lb & m]++) = h;
        h = xx[5]; c[h>>(lb+r) & newm]++;
        j = h>>lb & m; yy = ((uint32**)a)[j]++; *yy = h;
        _prestash((yy < (uint32*)b[j]) ? yy+2*LINE : (uint32*)(bitbucket+LINE-1));
      }
      for (; i < n; i++) {
        h = *(xx++);
        c[h>>(lb+r) & newm]++;
        *((uint32**)a)[h>>lb & m]++ = h;
      }
    } else if (s == 12) {
#if 1
      for (i = 0; i < n-1; i+=2, xx+=6) {
        _prefetch(xx + 48);
        h = xx[0]; c[h>>(lb+r) & newm]++;
        j = h>>lb & m; yy = a[j]; a[j] = yy+3;
        yy[0] = h; yy[1] = xx[1]; yy[2] = xx[2];
        h = xx[3]; c[h>>(lb+r) & newm]++;
        j = h>>lb & m; yy = a[j]; a[j] = yy+3;
        yy[0] = h; yy[1] = xx[4]; yy[2] = xx[5];
        _prestash((yy < (uint32*)b[j]) ? yy+2*LINE+2 : (uint32*)(bitbucket+LINE-1));
      }
      if (i < n) {
        h = xx[0]; c[h>>(lb+r) & newm]++;
        j = h>>lb & m; yy = a[j]; a[j] = yy+3;
        yy[0] = h; yy[1] = xx[1]; yy[2] = xx[2];
      }
#else
      for (i = 0; i < n; i++, xx+=3) {
        h = xx[0]; c[h>>(lb+r) & newm]++;
        j = h>>lb & m; yy = a[j]; a[j] = yy+3;
        yy[0] = h; yy[1] = xx[1]; yy[2] = xx[2];
      }
#endif
    }
  } else {
    uint64 *x = (uint64*)x0, *y;
    int64 w = s >> 3;
    switch (w) {
    case 1:
      for (i = 0; i < n-2; i+=3, x+=3) {
        _prefetch(x + 24);
        d = x[0]; c[d>>(lb+r) & newm]++; *(((uint64**)a)[d>>lb & m]++) = d;
        d = x[1]; c[d>>(lb+r) & newm]++; *(((uint64**)a)[d>>lb & m]++) = d;
        d = x[2]; c[d>>(lb+r) & newm]++; j = d>>lb & m;
        y = ((uint64**)a)[j]++; *y = d;
        _prestash((y < (uint64*)b[j]) ? y+LINE : bitbucket+LINE-1);
      }
      for (; i < n; i++) {
        d = *(x++);
        c[d>>(lb+r) & newm]++;
        *(((uint64**)a)[d>>lb & m]++) = d;
      }
      break;
    case 2:
      for (i = 0; i < n-1; i+=2, x+=4) {
        _prefetch(x + 24);
        d = x[0]; c[d>>(lb+r) & newm]++; 
        j = d>>lb & m; y = a[j]; a[j] = y+2;
        y[0] = d; y[1] = x[1];
        d = x[2]; c[d>>(lb+r) & newm]++;
        j = d>>lb & m; y = a[j]; a[j] = y+2;
        y[0] = d; y[1] = x[3];
        _prestash((y < (uint64*)b[j]) ? y+(LINE+1) : bitbucket+LINE-1);
      }
      if (i < n) {
        d = x[0]; c[d>>(lb+r) & newm]++;
        j = d>>lb & m; y = a[j]; a[j] = y+2;
        y[0] = d; y[1] = x[1];
      }
      break;
    case 3:
      for (i = 0; i < n; i++, x+=3) {
        _prefetch(x + 24);
        d = x[0]; c[d>>(lb+r) & newm]++; 
        j = d>>lb & m; y = a[j]; a[j] = y+3;
        y[0] = d; y[1] = x[1]; y[2] = x[2];
        _prestash((y < (uint64*)b[j]) ? y+(LINE+2) : bitbucket+LINE-1);
      }
      break;
    default: /* not optimized */
      for (i = 0; i < n; i++, x+=w) {
        _prefetch(x + 32);
        d = x[0]; c[d>>(lb+r) & newm]++;
        j = d>>lb & m; y = a[j]; a[j] = y+w;
        y[0] = d;
        for (j = 1; j < w; j++)
          y[j] = x[j];
      }
    }
  }
  actimer_stop(a_sortcount, 2, n);
}

// Expose the functionality of radix sorting precounted items without
// making new counts.
static void
usort_radix_pass(int64 n, void* x0, void* y0, int64 r, int64 lb,
                 uint64* c, size_t s)
{
  void* ptr[1<<(r+1)];
  sortcount(n, x0, y0, r, lb, 0, c, ptr, s);
}

static void
countzeros(uint32* x, int64 n, size_t s)
{
  int64 i, w = s >> 2, count = 0;
  for (i = 0; i < n*w; i++)
    if (x[i] == 0) {
      count++;
      printf("zero in position %d\n", (int)i);
    }
  printf("countzeros(%p,%"D",%"D") = %"D"\n", (void*)x, n, (int64)s, count);
}

static int64
usort_legacy_nonuniformsort(void* x, int64 n, size_t s, uint64 m,
                            void* y, int64 r0, void* z)
{
  uint64 c[1<<MAXR];
  int64 i, lb, r;
  void *swap, *tmp[2<<MAXR];

#if DEBUG
  printf("NUSORT(%"X",%"D",%"D",%"X",%"X",%"D")\n",
         (uint64)x, n, (int64)s, m, (uint64)y, r0);
#endif
  // countzeros(x,n,s);

  while (m != 0) {
    int64 d, ub, phase, phases, full;

    // Divide the current mask interval into phases
    lb = _trailz(m);
    ub = _trailz(m ^ (~UI64(0) << lb));
    d = ub - lb;
    if (d <= r0)
      { r = d; phases = 1; full = 1; }
    else {
      phases = (d+r0-1) / r0;
      r = (d+phases-1) / phases;
      full = d % phases;
      if (full == 0) full = phases;
    }

    // Execute the phases, swapping source and scratch arrays
    usort_count_field(x, n, s, lb, r, c);
    for (phase = 0; phase < phases; phase++) {
      int64 rr = (phase+1 == phases) ? 0 : r - (phase+1 == full);
      // Eliminate the final copy if possible
      if (phase+1 == phases && !OVERLAP(x,z,s*n))
        y = z;
#if DEBUG
      printf("Sorting into 2^%"D" pockets, counting 2^%"D" pockets\n", r, rr);
      printf("lb=%"D", ub=%"D", mask=%"X"\n", lb, ub, m);
#endif
      sortcount(n, x, y, r, lb, rr, c, tmp, s);
      // countzeros(y,n,s);
      swap = x, x = y, y = swap; 
      lb += r; r = rr;
    }
    m &= ~_maskr(ub);
  }

  // Now x points to the results.  Copy them to z[] if necessary.
  if (x != z) {
    actimer_start(a_copy, 2);
    if (s & 4)
      for (i = 0; i < n*(s>>2); i++)
        ((uint32*)z)[i] = ((uint32*)x)[i];
    else
      for (i = 0; i < n*(s>>3); i++)
        ((uint64*)z)[i] = ((uint64*)x)[i];
    actimer_stop(a_copy, 2, n);
  }

  return I64(0);
}


/*** USORT: RADIX SORT FOR UNIFORM DATA ***/

/* Pack items from 2^r pockets into the array dest[]; source[i] points
 * to the ith pocket and source[i+2^r] points just beyond its end.  The
 * number of words per item is only used to determine whether items are
 * in integral numbers of words.  The halfword code could be optimized
 * using memmove() or 64-bit loads and stores, but it's only called when
 * the data turned out not to be uniform.  The source and destination
 * arrays can overlap, but if so, then dest[k*w] is at a lower address
 * than the kth source item for every k, so sequential copying in the
 * natural order will work. */
static void
repack(int64 r, void** source, void* dest, size_t s, int64 n) {
  int64 i;

  actimer_start(a_repack, 2);
  if (s & 4) {
    uint32 *pp, *qq, *tt = (uint32*)dest;
    for (i = 0; i < I64(1)<<r; i++) {
      pp = (uint32*)source[i];
      qq = (uint32*)source[(I64(1)<<r)+i];
      for (; pp < qq; pp++, tt++)
        *tt = *pp;
    }
  } else {
    uint64 *p, *q, *t = (uint64*)dest;
    for (i = 0; i < I64(1)<<r; i++) {
      p = (uint64*)source[i];
      q = (uint64*)source[(I64(1)<<r)+i];
      for (; p < q; p++, t++)
        *t = *p;
    }
  }
  actimer_stop(a_repack, 2, n);
}

/* Pack items from 2^r pockets into the array dest[], and perform
 * an insertion sort, using the mask m to restrict the sort keys.
 * Again source[i] points to the ith pocket and source[i+2^r]
 * points just beyond its end.  Tricky point: some of the source
 * pockets can share space with the destination.  If they do, then
 * the nth source item must be at dest[n+w-1] or higher. */

static void
repacksort(int64 r, void** source, void* dest, uint64 m,
           size_t s, int64 n)
{
#if DEBUG
  printf("Joining 2^%"D" pockets with insertion sort\n", r);
#endif
  actimer_start(a_repacksort, 2);

  DEFINE_MASK(mask, s, m);
  near_sort_f* func = CODELETS(s).nearsort;
  divbymul_t recip = CODELETS(s).recip;
  if (s > 24)
    _divbymul_prep(s, &recip);
    
  char* t = dest;
  for (int64 i = 0; i < I64(1)<<r; i++) {
    char* p = source[i];
    char* q = source[(I64(1)<<r)+i];
    uint64 k = q - p;
    if (k > 0)
      (*func)(_divbymul63(k, recip), (void*)p, (void*)t, mask, s);
    t += k;
  }

  actimer_stop(a_repacksort, 2, n);
}

/* The main subroutine: sorts from 2^s pockets to 2^t pockets
 * according to bit positions lb:lb+t-1.  The ith source pocket begins
 * at source[i] and ends just before source[i+2^s].  The jth
 * destination pocket begins at target[j] and has size bs (in 64-bit
 * words), of which the last w * ceiling(LINE/w) words are reserved as
 * padding.  There can be at most one gap in the sequence of
 * destination pockets.  Pockets must be word-aligned, and also
 * cache-aligned if prestashing is in effect.
 *
 * Returns 0 if successful and 1 if some pocket overflowed.  Upon
 * a successful return, target[j+2^t] points to the first word
 * beyond the data stored in the jth pocket. */
static int
scatter(int64 s, uint64** source, int64 t, uint64** target,
        int64 lb, uint64 bs, size_t z, int64 n) {
  uint64 **a;
  uint64 *b0, *b1, * restrict p, *q, *x;
  uint64 d, k, m, pad;
  int64 i, j;

#if DEBUG
  printf("Sorting from 2^%"D" pockets to 2^%"D" pockets\n", s, t);
#endif
  actimer_start(a_scatter, 2);
  assert((8*bs) % z == 0);
  {
    // need pad >= LINE, and 8*pad must be a multiple of z
    int64 w = z >> (z & 4 ? 2 : 3);
    pad = w * ((LINE + w-1) / w);
  }
  /* find barriers b0 and b1 */
  b0 = NULL;
  a = target + (I64(1)<<t);
  a[0] = p = target[0];
  for (j = 1; j < I64(1)<<t; j++) {
    q = target[j];
    if (q != p + bs) {
      assert(b0 == NULL);
      b0 = p + bs - pad;
    }
    a[j] = p = q;
    _prestash(q);
  }
  b1 = p + bs - pad;
#if DEBUG
  printf("b0=%"X", b1=%"X"\n", (uint64)b0, (uint64)b1);
#endif

  m = (UI64(1) << t) - 1;
  for (i = 0; i < I64(1)<<s; i++) {
    uint64 fail = 0;
    p = source[i];
    q = source[(I64(1)<<s)+i];
    /* inner loop optimized separately for each z */
    switch (z >> 2) {
    case 1:
      {
        uint32 h, *xx, *pp = (uint32*)p, *qq = (uint32*)q;
        uint32 *bb0 = (uint32*)b0, *bb1 = (uint32*)b1;
        for (; pp < qq-5; pp+=6) {
          _prefetch(pp + 96);
          for (j = 0; j < 6; j++) {
            h = pp[j]; xx = ((uint32**)a)[h>>lb & m]++; *xx = h;
            fail |= (xx == bb0) || (xx == bb1);
          }
          if (fail) goto bailout;
          _prestash(xx + 2*LINE);
        }
        for (; pp < qq; pp++) {
          h = pp[0]; xx = ((uint32**)a)[h>>lb & m]++; *xx = h;
          if (xx == bb0 || xx == bb1) goto bailout;
        }
        break;
      }
    case 3:
      {
        uint32 h, *xx, *pp = (uint32*)p, *qq = (uint32*)q;
        uint32 *bb0 = (uint32*)b0, *bb1 = (uint32*)b1;
        for (; pp < qq; pp+=3) {
          h = pp[0]; k = h>>lb & m;
          xx = ((uint32**)a)[k]; ((uint32**)a)[k] = xx+3;
          xx[0] = h; xx[1] = pp[1]; xx[2] = pp[2];
          if (xx == bb0 || xx == bb1) goto bailout;
        }
        break;
      }
    case 2:
      for (; p < q; p++) {
        d = p[0]; x = a[d>>lb & m]++; *x = d;
        if (x == b0 || x == b1) goto bailout;
      }
      break;
    case 4:
      for (; p < q; p+=2) {
        d = p[0]; k = d>>lb & m; x = a[k]; a[k] = x+2;
        x[0] = d; x[1] = p[1];
        if (x == b0 || x == b1) goto bailout;
      }
      break;
    case 6:
      for (; p < q; p+=3) {
        _prefetch(p + 48);
        d = p[0]; k = d>>lb & m; x = a[k]; a[k] = x+3;
        x[0] = d; x[1] = p[1]; x[2] = p[2];
        if (x == b0 || x == b1) goto bailout;
        /* the following is safe under our restrictive assumptions */
        _prestash(x + LINE + 2);
      }
      break;
    default: /* not optimized */
      {
        int64 w = z >> 3;
        for (; p < q; p+=w) {
          _prefetch(p + 48);
          d = p[0]; k = d>>lb & m; x = a[k]; a[k] = x+w;
          x[0] = d;
          for (j = 1; j < w; j++)
            x[j] = p[j];
          if (x == b0 || x == b1) goto bailout;
          _prestash(x + (LINE + w-1));
        }
      }
    }
  }
  actimer_stop(a_scatter, 2, n);

  /* test for overflow */
  for (j = 0; j < I64(1)<<t; j++)
    if (a[j] > target[j] + bs - pad) {
#if DEBUG
      printf("Pocket %"D" overflowed (%"U" > %"U")\n",
             j, (uint64)(a[j] - target[j]), bs - pad);
#endif
      return 1;
    }
  return 0;

 bailout:
#if DEBUG
  printf("Some pocket hit barrier\n");
#endif
  actimer_stop(a_scatter, 2, 0);
  return 1;
}

static uint64
usort_make_serial_plan(int64 n0, int64 n1, size_t s, uint64 m, int64 r, plan_t *plan)
{
  int64 i, p, avg, sigma, bs, blox, room, run, span, unit;

  // Figure out how many bits we would like to sort on.  We would like
  // to leave an average of less than 2 or 4 items per category,
  // depending on the platform.
  span = MAX(1, (64 - NISORT_LGSIZE) - _leadz(n1));
  span = MIN(_popcnt(m), span);
  i = _leadz(m);
  run = _leadz(m ^ (~UI64(0) >> i)) - i;
  if (run < span) {
    // If the upper part of the mask is not contiguous, use nusort instead.
    // Figure out what part of the mask it should use.
    if (_popcnt(m) <= span)
      return m;
    for (i = 64 - i - run; run < span; --i)
      run += (m >> (i-1)) & 1;
    return m &~ ((UI64(1)<<i) - 1);
  }
  if (plan == NULL)
    return UI64(0);

  // Divide the task into phases and adjust the radix
  p = (span + r-1) / r;
  if (p*r > run) {
    r = (run + p - 1) / p;
    plan->lb = 64 - i - run;
  } else
    plan->lb = 64 - i - p*r;
  plan->ub = 64 - i;
  plan->lgradix = r;
  plan->phases = p;

  // Compute the block size and the number of words in a "unit": the
  // least common multiple the of item and cache line sizes.  When
  // choosing the block size, we allow the number of items in a bucket
  // to vary by at least 5 standard deviations.  Normally we model this
  // number as Poisson, but killing singletons increases the variance,
  // relative to the mean, by a factor of up to 2.08196.  For simplicity
  // we use a factor of 2 + 21/256 = 2.08203.
  avg = (n1 >> r) + 1;
  sigma = usort_oversqrt(plan->kill ? 2*avg + (21*avg >> 8) : avg);
  if (!(s & 4)) {
    int64 w = s >> 3;
    i = _trailz(LINE) - _trailz(w);
    unit = w << MAX(i,0);
    bs = w * (avg + 5 * sigma) + LINE;
  } else if (s == 4) {
    unit = LINE;
    bs = (avg + 5 * sigma + 1) / 2 + LINE;
  } else {
    unit = (s >> 2) * LINE;
    bs = ((s >> 2) * (avg + 5 * sigma) + 1 >> 1) + LINE;
  }

  // Round the block size up to an integral number of units --
  // an odd number if unit is a power of two, to fill the cache better
  if (_popcnt(unit) == 1)
    bs = ((bs + unit-1) &~ (2*unit-1)) + unit;
  else
    bs = ((bs + unit-1) / unit) * unit;
  plan->bs = bs;

  // Compute the scratch space requirement
  if (p > 1) {
    // Decide how many pockets will fit in the x array, accounting
    // for padding at the beginning and cache alignment.  The padding
    // ensures that when repacking items into the original array,
    // no source item partially overlaps its destination.
    room = (s * n0 >> 3) - (LINE-1) - (s > 8 ? s+7 >> 3 : 0);
    room = (room > 0) ? ((room / bs) &~ 1) : 0;
    blox = (2 << r) - room;
  } else {
    // If there is only one phase, we don't need pockets in the x array
    room = 0;
    blox = (I64(1) << r);
  }
  plan->room = room;
  plan->need = blox * bs + LINE - (s > 4);
  return UI64(0);
}

static uint64_t
usort_legacy_uniformsort(void* x, int64 n, size_t s, uint64 m,
                         void* y, plan_t *plan, void* z)
{
  uint64 counts[4<<MAXR];
  uint64 **source, **target, **work, *p, *q;
  void *bounds[2];
  int64 i, full, low, phase;
  int64 r = plan->lgradix, lb = plan->lb, ub = plan->ub,
    phases = plan->phases, bs = plan->bs, room = plan->room;

#if DEBUG
  printf("USORT(%p,%"D",%"D",%"X",%p,%"D",%p)\n",
         x, n, (int64)s, m, y, plan->lgradix, z);
  printf("bs = %"D" words\n", bs);
#endif
  // countzeros(x,n,s);

  /* STEP 0: setup, with cache alignment and padding */
  full = (plan->ub - plan->lb) % phases;
  if (full == 0) full = phases;
  source = (uint64**)counts;
  target = (uint64**)(counts + (2 << r));
  p = ALINE(y);
  q = ALINE((char*)x + (s>8 ? s : 0));

  /* STEP 1: perform the first sort into 2^r pockets */
  for (i = 0; i < I64(1)<<r; i++)
    source[i] = p, p += bs;
  bounds[0] = x;
  bounds[1] = (void*)((char*)x + n * s);
  phase = 0;
  if (scatter(0, (uint64**)bounds, r, source, lb, bs, s, n))
    goto finish;
  lb += r; phase = 1;

  /* STEP 2: repeatedly sort from 2^r pockets to 2^r pockets */
  if (phase < phases) {
    for (i = 0; i < room; i++)
      target[i] = q, q += bs;
    for (; i < I64(1)<<r; i++)
      target[i] = p, p += bs;
    for (; phase < full; phase++, lb += r, SWAP(source,target,work)) {
      if (scatter(r, source, r, target, lb, bs, s, n))
        goto finish;
    }
  }

  /* STEP 3: sort from 2^r pockets to 2^(r-1) pockets */
  if (phase < phases) {
    /* join up pockets in pairs; they remain composed of units */
    for (i = 1; i < I64(1) << (r-1); i++)
      target[i] = target[2*i];
    bs = 2 * bs;
    if (scatter(r, source, r-1, target, lb, bs, s, n))
      goto finish;
    phase++, lb += r-1, SWAP(source,target,work);
  }

  /* STEP 4: repeatedly sort from 2^(r-1) into 2^(r-1) pockets */
  if (phase < phases) {
    for (i = 1; i < I64(1) << (r-1); i++)
      target[i] = target[2*i];
    for (; phase < phases; phase++, lb += r-1, SWAP(source,target,work))
      if (scatter(r-1, source, r-1, target, lb, bs, s, n))
        goto finish;
  }

  /* STEP 5: pack answers into destination array */
 finish:
  low = (_trailz(m) < plan->lb);
  if (low && lb == ub)
    repacksort(r - (phase > full), (void**)source, z, m, s, n);
  else if (phase > 0)
    repack(r - (phase > full), (void**)source, z, s, n);
  else if (z != x)
    memmove(z, x, n*s);

  /* STEP 6: return the mask on which nusorting is required */
#if WARN
  if (lb != ub)
    printf("usort warning: among %"D" keys, bits %"D":%"D" are nonuniform\n",
           n, lb, lb-1 + r - (phase >= full));
#endif
  return (lb == ub) ? I64(0) : (low ? m : m &~ ((UI64(1)<<lb) - 1));
}


/*** CODE THAT IS COMMON TO UNIFORM AND NON-UNIFORM SORTING ***/

static int64 mainsort(void* x, int64 n, size_t s, uint64 m,
                      void* y, size_t t, int64 r, plan_t *plan, void* z);

// This sorter does a partitioning step in-place and calls back
// to mainsort(), if necessary, to sort the pieces.
static int64
inplacesort(void* x, int64 n, size_t s, uint64 m,
            void* y, size_t t, int64 r0, plan_t* plan,
            void* z)
{
  plan_t newplan;
  uint64 c[1<<MAXRX], mm, m0;
  int64 i, lb, r, rmax, nmin, nmax, uniform;

  // Determine how many bits to partition on, and where they are.
  i = _leadz(m);
  rmax = _leadz(m ^ (~UI64(0) >> i)) - i;
  r = (plan != NULL) ? plan->lgradix : 0;
  if (r == 0) r = rmax;
  r = MIN(BESTRX, r);
  rmax = MIN(MAXRX, rmax);
  // Try to improve efficiency in the endgame: Partition on one more
  // bit if it's allowed and avoids further partitioning.
  r += ((n >> r) >= SHORT && (n >> r) < 2*SHORT && r < rmax);
  assert(r > 0 && r <= MAXRX);
  lb = 64 - i - r;

  // Do the partitioning.
  usort_inplace_radix_exchange(x, n, s, lb, r, c, false);

  // Finish immediately if possible
  mm = m &~ (((UI64(1)<<r)-1) << lb);
  if (mm == 0) {
    if (z != x)
      memmove(z, x, n * s);
    return I64(1);
  }
  if (plan != NULL && n <= SHORT<<r) {
    usort_legacy_nearsort(x, n, s, m, z);
    return I64(1);
  }

  // In the uniform case, check whether things still look uniform and
  // if so, find a good plan for all the subproblems
  uniform = (plan != NULL);
  if (uniform && t > 0) {
    newplan.kill = plan->kill;
    nmin = n, nmax = 0;
    for (i = 0; i < I64(1)<<r; i++)
      nmin = MIN(nmin, c[i]), nmax = MAX(nmax, c[i]);
    uniform = (nmin >= n >> (r+1)) && (nmax <= n >> (r-1));
    if (uniform) {
      m0 = usort_make_serial_plan(nmin, nmax, s, mm, r0, &newplan);
      uniform = (m0 == 0);
    }
  }

  // Now deal with the subintervals
  plan = uniform ? &newplan : NULL;
  for (i = 0; i < I64(1)<<r; i++) {
    void* x0 = x;
    // Do as much short sorting as possible
    n = 0;
    for (; i < I64(1)<<r && c[i] <= SHORT; i++) {
      x = (char*)x + c[i] * s;
      n += c[i];
    }
    if (n > 0) {
      if (n > 1)
        usort_legacy_nearsort(x0, n, s, m, z);
      z = (char*)z + n * s;
    }
    // Sort recursively if necessary
    if (i < I64(1)<<r) {
#if !defined(NDEBUG)
      int64 ans =
#endif
        mainsort(x, c[i], s, mm, y, t, r0, plan, z);
      assert(ans >= 0);
      x = (char*)x + c[i] * s;
      z = (char*)z + c[i] * s;
    }
  }
  return I64(1);
}

// The function mainsort() dispatches all sorting requests not involving
// KILLUNIQUES.  It sorts from x[] to z[], using y[] as scratch space.
// It assumes that x is non-NULL, that either y is non-NULL or t is
// zero, and that all other parameters have valid values.  Nonuniform
// keys are signified by a null plan.  The plan can also be blank
// (plan->lgradix == 0), meaning the keys are uniform and the mask is
// acceptable for uniformsort(), but no plan has been made yet.  Return
// value: 0 if the sort was stable, 1 if unstable.
static int64
mainsort(void* x, int64 n, size_t s, uint64 m,
         void* y, size_t t, int64 r, plan_t *plan,
         void* z)
{
  // Figure out whether we have enough scratch space or whether we must
  // do some sorting in place.  Ideally we would always sort in place for
  // small enough n, but we aren't updating the legacy code.
  size_t bulk = n * s;
  int64 uniform = (plan != NULL);
  int go = (t >= bulk + uniform);
  if (go && uniform) {
    // In the uniform case, a plan is needed
    if (plan->lgradix == 0)
      usort_make_serial_plan(n, n, s, m, r, plan);
    go = (t >= sizeof(uint64) * plan->need);
  }

  // Decide how to sort
  if (!go) {
    return inplacesort(x, n, s, m, y, t, r, plan, z);
  } else if (uniform) {
    uint64 m0 = usort_legacy_uniformsort(x, n, s, m, y, plan, z);
    // If uniform sort failed, proceed to nonuniform sort.
    // It requires no more scratch space.
    return m0 ? usort_legacy_nonuniformsort(z, n, s, m0, y, r, z) : I64(0);
  } else
    return usort_legacy_nonuniformsort(x, n, s, m, y, r, z);
}


/*** REMOVING UNMATCHED ITEMS AND SORTING THE REMAINDER ***/

static int64
remove_unmatched(void* x, int64 n, size_t s, int64 lb, int64 h,
                 uint64* ht, void* y)
{
  actimer_start(a_killuniq, 2);
  memset(ht, 0, (size_t)1 << h-3);
  usort_bitfield_t field = { .low = lb, .span = h };
  int64_t k = (*CODELETS(s).cull)(n, field, x, ht, y, x, s);
  actimer_stop(a_killuniq, 2, n);
  return k;
}

static int64
usort_legacy_killsort(void* x, int64 n, size_t s, uint64 m,
                      void* y, size_t t, int64 r, void* z)
{
  plan_t splan = { true };

#if DEBUG
  printf("KSORT(%p,%"D",%"D",%"X",%p,%"D",%"D",%p)\n",
         x, n, (int64)s, m, y, t, r, z);
#endif

  // Compute the number of bits to hash on
  int64 logn = 63 - _leadz(n);  // this is floor(log2(n)), or -1 if n==0
  int64 h = MIN(_popcnt(m), logn+4);
  if (logn < MAXHB-1 && h > MAXHB)
    h = MAXHB;

  // If the task is too small, or we won't get enough cutdown, just sort
  if (h < MINHB || _popcnt(m) <= logn) {
    mainsort(x, n, s, m, y, t, r, &splan, z);
    return n;
  }

  // Do we want to hash on this many bits?  And if so, do we have
  // enough scratch space for the hash table and n/2 duplicates?
  if (h > MAXHB || t < ((size_t)1 << (h-3)) + (n*s >> 1)) {
    // No, so we must partition the input and operate on the pieces
    uint64 c[1<<MAXRX];
    int64 i, k, lb;
    int64 rx = MIN(BESTRX, r);
    // We have _popcnt(m) >= MINHB > MAXRX >= rx
    assert(_popcnt(m) > rx);
    lb = 64 - _leadz(m) - rx;
    usort_inplace_radix_exchange(x, n, s, lb, rx, c, false);
    m = m &~ (_maskr(rx) << lb);
    // Note that m cannot be zero here
    n = 0;
    for (i = 0; i < I64(1)<<rx; i++) {
      int64 ci = c[i];
      k = usort_legacy_killsort(x, ci, s, m, y, t, r, z);
      x = (char*)x + ci * s;
      z = (char*)z + k * s;
      n += k;
    }
    return n;
  } else {
    // Do the hashing here, and sort the output
    uint64* ht = (uint64*)y;
    int64 lb = 64 - _leadz(m) - h;
    int64 k = remove_unmatched(x, n, s, lb, h, ht, ht + (1 << (h-6)));

    mainsort(x, k, s, m, y, t, r, &splan, z);
    return k;
  }
}


/*** TOP-LEVEL FUNCTIONS ***/

// Find out which data bits vary, assuming n > 0
static uint64
nonconstant(void* x, int64 n, size_t s) {
  uint64 m = 0;
  int64 i;

  if (s & 4) {
    uint32* pp = (uint32*)x;
    uint32 v = pp[0];
    int64 w = s >> 2;
    for (i = 1, pp += w; i < n; i++, pp += w)
      m |= *pp ^ v;
  } else {
    uint64* p = (uint64*)x;
    uint64 v = p[0];
    int64 w = s >> 3;
    for (i = 1, p += w; i < n; i++, p += w)
      m |= *p ^ v;
  }

  return m;
}

// The primary interface to applications:
int64
usortx(void* x, int64 n, size_t s, uint64 m,
       void* y, size_t t, uint64 flags)
{
  // Begin with no plan
  plan_t splan = { false }, *plan;
  size_t tbest;
  uint64 low, newm, *y0 = y;
  int64 ans, r;
  bool uniform, unstable;

  // Check and adjust parameters
  if (flags &~ USORT_LEGACYFLAGS)
    return I64(-5);
  if (sizeof(uint64*) > sizeof(uint64))
    return I64(-4);
  low = (s & 4) ? 3 : 7;
  if ((x != NULL && ((intptr_t)x & low) != 0) ||
      (y != NULL && ((intptr_t)x & low) != 0))
    return I64(-3);
  if (s == 0 || ((s & 7) != 0 && s != 4 && s != 12))
    return I64(-2);
  if (n < 0 || m == 0 || ((s & 4) && m>>32 != 0) ||
      _leadz(n) + _leadz(s) <= 64)
    return I64(-1);
  if (n <= 1)
    return I64(0);
  actimer_start(a_overhead, 1);
  prepare_codelets();
  r = (flags & USORT_BIGPAGES) ? BESTRBIG : BESTR;
  uniform = (flags & USORT_UNIFORM) != 0;
  unstable = (flags & (USORT_UNSTABLE | USORT_KILLUNIQUES)) != 0;

  if (flags & USORT_PAREMASK)
    m &= nonconstant(x, n, s);

  // In the uniform case, figure out as much of the plan as we can.
  // (If our scratch space is given, we can't complete the plan yet,
  // because we might have to do some in-place partitioning first.)
  // Use nusort if the bits we need to sort on are not contiguous.
  splan.kill = (flags & USORT_KILLUNIQUES) != 0;
  plan = (x == NULL || y == NULL) ? &splan : NULL;
  newm = uniform ? usort_make_serial_plan(n, n, s, m, r, plan) : 0;
  if (newm != 0)
    uniform = false;
  else
    newm = m;

  // Prepare scratch space if necessary.  First figure out how much
  // we would need to sort stably, and then reduce it if permitted.
  // For best performance we want to use half the cache for scratch
  // and leave the other half for segments of the original array.
  if (x == NULL || y == NULL) {
    tbest = uniform ? sizeof(uint64) * splan.need : n * s;
    if (unstable || (x != NULL && t > 0 && t < tbest))
      tbest = MIN(tbest, (size_t)(CACHE_KB) << 9);
    if (x == NULL)
      return (int64)tbest;
    // Here y == NULL, and we prefer 'tbest' bytes of scratch space.
    if (t == 0 || t > tbest)
      t = tbest;
    while ((y = malloc(t)) == NULL)
      if ((t >>= 4) < (s << r) + sizeof(uint64)*(LINE-1))
        break;
    if (y == NULL)
      t = 0;
  } else {
    if (unstable)
      t = MIN(t, (size_t)(CACHE_KB) << 9);
  }

  // Execute the sort, with or without a known plan
  if (uniform && (flags & USORT_KILLUNIQUES) && t > 0 &&
      _leadz(m) + _popcnt(m) + _trailz(m) == 64)
    ans = usort_legacy_killsort(x, n, s, m, y, t, r, x);
  else {
    plan = (uniform ? &splan : NULL);
    ans = mainsort(x, n, s, newm, y, t, r, plan, x);
    if (m != newm)
      usort_legacy_nearsort(x, n, s, m, x);
    if (flags & USORT_KILLUNIQUES)
      ans = n;
  }
  if (y0 == NULL && y != NULL)
    free(y);
  actimer_stop(a_overhead, 1, n);
  return ans;
}

// The simple entry point for usort
int64
usort(uint64* x, int64 n, int64 lb, int64 ub) {
  uint64 m = ((UI64(1) << ub) << 1) - (UI64(1) << lb);
  if (lb < 0 || ub > 63 || ub < lb)
    return I64(-2);
  return usortx(x, n, sizeof(uint64), m, NULL, 0, USORT_UNIFORM);
}

// The simple entry point for nusort
int64
nusort(uint64* x, int64 n, int64 lb, int64 ub) {
  uint64 m = ((UI64(1) << ub) << 1) - (UI64(1) << lb);
  if (lb < 0 || ub > 63 || ub < lb)
    return I64(-2);
  return usortx(x, n, sizeof(uint64), m, NULL, 0, 0);
}
