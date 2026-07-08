// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Codelets for radix-exchange sorting and its nonuniform
// counterpart (which generalizes quicksort).


#include <assert.h>
#include "private.h"
#include "lowlevel_x.h"

#defcases (Dir,Step) = (inc,+1), (dec,-1)
# defcases (Type,Key) = (1w,w0),(2w,w0),(2w,w1),(3w,w0),(3w,w1),(3w,w2),(4w,w0),(4w,w1),(4w,w2),(4w,w3),(1h,h0),(3h,h01),(3h,h2),(5h,h01),(5h,h23),(5h,h4),(7h,h01),(7h,h23),(7h,h45),(7h,h6)

static void
rxpart_##Key##_of_##Type##_##Dir(const uint64_t counts[], void* array, 
                                 usort_bitfield_t field, ssize_t s)
{
  int64_t shift = field.low & 63;
  uint64_t m = (UINT64_C(1) << field.span) - 1;
  item_##Type##_t *a[m+1], *b[m+1], *p, *q, x, y;

  // Convert counts to pointers and upper bounds
  p = array;
  for (uint64_t i = 0, j = ((1 - Step)/2)*m; i <= m; i++, j += Step)
    a[j] = p, p += counts[j], b[j] = p;

  for (uint64_t i = 0; i <= m; i++)
    while (a[i] < b[i]) {
      uint64_t k;
      q = a[i];
      _prefetch((char*)q + 64);
      x = *q;
      while ((k = KEY_##Key(x) >> shift & m) != i) {
        p = a[k]++;
        _prefetch((char*)p + 64);
        y = *p, *p = x, x = y;
      }
      *(a[i]++) = x;
    }
}

# endcases
#endcases


static void
rxpart_tidy(const uint64_t counts[], void* array, 
            usort_bitfield_t field, ssize_t s)
{
  uint64_t flip = (int64_t)s >> 63;
  s = (s < 0) ? -s : s;
  assert(s > 0 && !(s & 7));

  int64_t shift = field.low & 63;
  int64_t word = field.low >> 6;
  uint64_t m = (UINT64_C(1) << field.span) - 1;
  uint64_t *a[m+1], *b[m+1], *p, *q, t;
  uint64_t i, j, k;
  int64_t w = s >> 3;

  p = array;
  for (i = 0, j = m & flip; i <= m; i++, j += 1+2*flip)
    a[j] = p, p += w * counts[j], b[j] = p;
  
  // Do the exchange using swaps in memory
  for (i = 0; i <= m; i++)
    while (a[i] < b[i]) {
      q = a[i];
      _prefetch(q + 8 + w);
      while ((k = q[word] >> shift & m) != i) {
        p = a[k];
        _prefetch(p + 8 + w);
        a[k] = p + w;
        for (j = 0; j < w; j++)
          t = p[j], p[j] = q[j], q[j] = t;
      }
      a[i] = q + w;
    }
}

static void
rxpart_messy(const uint64_t counts[], void* array, 
             usort_bitfield_t field, ssize_t bytes)
{
  const uint64_t flip = (int64_t)bytes >> 63;
  bytes = (bytes < 0) ? -bytes : bytes;
  const int64_t shift = field.low & 63;
  const int64_t word = field.low >> 6;
  const uint64_t mask = (UINT64_C(1) << field.span) - 1;
  const uint64_t w = (bytes + 7) >> 3;
  uint64_t i, j, k, x;

  PACK_DECL_UINT64(mask+1, 1, bytes);
  char* a = array;
  for (i = 0, j = mask & flip; i <= mask; i++, j += 1+2*flip) {
    REPACK_INIT_UINT64(j, counts[j], a);
    a += counts[j] * bytes;
  }

  for (i = 0; i <= mask; i++)
    while (! REPACK_EMPTY_UINT64(i)) {
      uint64_t* q = t[i];
      while ((k = q[word] >> shift & mask) != i) {
        uint64_t* p = t[k];
        for (j = 0; j < w; j++)
          (x = p[j], p[j] = q[j], q[j] = x);
        REPACK_ADVANCE_UINT64(k);
      }
      REPACK_ADVANCE_UINT64(i);
    }
  // All the buffers are now empty, so they have been repacked
}


// Codelet dispatch

static radix_exchange_f* const fullword_rxparts[2][4][4] = {
#defcases Dir = inc, dec
  { { &rxpart_w0_of_1w_##Dir, NULL, NULL, NULL },
    { &rxpart_w0_of_2w_##Dir, &rxpart_w1_of_2w_##Dir, NULL, NULL },
    { &rxpart_w0_of_3w_##Dir, &rxpart_w1_of_3w_##Dir, &rxpart_w2_of_3w_##Dir, NULL },
    { &rxpart_w0_of_4w_##Dir, &rxpart_w1_of_4w_##Dir, &rxpart_w2_of_4w_##Dir, &rxpart_w3_of_4w_##Dir } },
#endcases
};

static radix_exchange_f* const halfword_rxparts[2][4][4] = {
#defcases Dir = inc, dec
  { { &rxpart_h0_of_1h_##Dir, NULL, NULL, NULL },
    { &rxpart_h01_of_3h_##Dir, &rxpart_h2_of_3h_##Dir, NULL, NULL },
    { &rxpart_h01_of_5h_##Dir, &rxpart_h23_of_5h_##Dir, &rxpart_h4_of_5h_##Dir, NULL },
    { &rxpart_h01_of_7h_##Dir, &rxpart_h23_of_7h_##Dir, &rxpart_h45_of_7h_##Dir, &rxpart_h6_of_7h_##Dir } },
#endcases
};

radix_exchange_f*
usort_codelet_radix_exchange(const usort_task_t* task, usort_bitfield_t field)
{
  if (task->s_item <= 32 && !(task->s_item & 3) && !(task->flags & USORT_GENERIC)) {
    bool reverse = (task->flags & USORT_REVERSE);
    if (task->s_item & 4)
      return halfword_rxparts[reverse][task->n_words - 1][field.low >> 6];
    else
      return fullword_rxparts[reverse][task->n_words - 1][field.low >> 6];
  }
  return (task->s_item & 7) == 0 ? &rxpart_tidy : &rxpart_messy;
}


/*** IN-PLACE EXCHANGE W.R.T. SPLITTERS ***/

#defcases (Type,Key) = (1w,w0),(2w,w0),(2w,w1),(3w,w0),(3w,w1),(3w,w2),(4w,w0),(4w,w1),(4w,w2),(4w,w3)
# loop Power = 1,6
static void
splitex##Power##_##Key##_of_##Type
  (const uint64_t counts[], void* array, usort_splitfield_t field,
   const uint64_t* splitters, ssize_t s)
{
  uint64_t flip = (int64_t)s >> 63;
  s = (s < 0) ? -s : s;
  assert(s == sizeof(item_##Type##_t));
  assert(field.power == Power);

  const uint64_t parts = UINT64_C(1) << Power;
  item_##Type##_t *a[1<<Power], *b[1<<Power], *p, *q, x, y;
  uint64_t i, j;
  
  p = array;
  for (i = 0, j = (parts-1) & flip; i < parts; i++, j += 1+2*flip)
    (a[j] = p, p += counts[j], b[j] = p);

  const uint64_t top = splitters[1 << Power-1];

  // The double-speed exchange algorithm, which is quite tricky.
  // As written, it can read just beyond pockets 0 and 1, which is
  // harmless if it stays within the array but otherwise could crash.
  if (!flip && counts[0] > 0 && counts[1] > 0 && p > b[1]) {
    item_##Type##_t x0, x1, y0, y1, *p0, *p1, *q0, *q1;
    uint64_t k0, k1;
    x0 = *(a[0]++); x1 = *(a[1]++);
    q0 = b[0]; q1 = b[1];
    do {
      uint64_t v0 = x0.Key & field.mask;
      uint64_t v1 = x1.Key & field.mask;
      k0 = (v0 >= top) ? (1 << Power-1) : 0;
      k1 = (v1 >= top) ? (1 << Power-1) : 0;
#loop Height = Power-2, 0, -1
      k0 += (v0 >= splitters[k0 + (1 << Height)]) ? (1 << Height) : 0;
      k1 += (v1 >= splitters[k1 + (1 << Height)]) ? (1 << Height) : 0;
#endloop
      p0 = a[k0]++;
      p1 = a[k1]++;
      y0 = x0; x0 = *p0;
      y1 = x1; x1 = *p1;
      _prefetch((uint64_t*)(p0+1) + 8);
      _prefetch((uint64_t*)(p1+1) + 8);
      p0[-(k0 < 2)] = y0;
      p1[-(k1 < 2)] = y1;
    } while (((p0 != q0 && p0 != q1) || k0 >= 2) &&
             ((p1 != q0 && p1 != q1) || k1 >= 2));
    // clean up here!
    if (a[0] > q0) a[0] = q0;
    else *(--a[0]) = (k1 == 1 ? x0 : x1);
    if (a[1] > q1) a[1] = q1;
    else *(--a[1]) = (k1 == 0 ? x0 : x1);
  }

  // the usual exchange algorithm
  for (i = 0; i < parts; i++)
    while (a[i] < b[i]) {
      q = a[i];
      _prefetch((uint64_t*)(q+1) + 8);
      x = *q;
      do {
        uint64_t v = x.Key & field.mask;
        uint64_t k = (v >= top) ? 1 << Power-1 : 0;
#loop Height = Power-2, 0, -1
        k += (v >= splitters[k + (1 << Height)]) ? (1 << Height) : 0;
#endloop
        if (k == i)
          break;
        p = a[k]++;
        _prefetch((uint64_t*)(p+1) + 8);
        y = *p, *p = x, x = y;
      } while (1);
      *q = x;
      a[i] = q + 1;
    }
}
# endloop
#endcases

static void
splitex_tidy(const uint64_t counts[], void* array, usort_splitfield_t field,
             const uint64_t* splitters, ssize_t s)
{
  uint64_t flip = (int64_t)s >> 63;
  s = (s < 0) ? -s : s;
  assert(s > 0 && !(s & 7));

  uint64_t w = s >> 3;
  uint64_t parts = UINT64_C(1) << field.power;
  uint64_t *a[parts], *b[parts], *p, *q;
  uint64_t i, j, k, x;

  p = array;
  for (i = 0, j = (parts-1) & flip; i < parts; i++, j += 1+2*flip)
    (a[j] = p, p += w * counts[j], b[j] = p);

  // Do the exchange using swaps in memory
  for (i = 0; i < parts; i++)
    while (a[i] < b[i]) {
      q = a[i];
      _prefetch(q + 8 + w);
      do {
        x = q[field.word] & field.mask;
        k = 0;
        for (j = parts >> 1; j != 0; j >>= 1)
          if (splitters[k+j] <= x)
            k += j;
        if (k == i)
          break;
        p = a[k];
        _prefetch(p + 8 + w);
        a[k] = p + w;
        for (j = 0; j < w; j++)
          (x = p[j], p[j] = q[j], q[j] = x);
      } while (1);
      a[i] = q + w;
    }
}

static void
splitex_messy(const uint64_t counts[], void* array, usort_splitfield_t field,
              const uint64_t* splitters, ssize_t s)
{
  const uint64_t flip = (int64_t)s >> 63;
  const size_t bytes = (s < 0) ? -s : s;
  const uint64_t w = (bytes + 7) >> 3;
  const uint64_t parts = UINT64_C(1) << field.power;
  uint64_t i, j, k, x;

  PACK_DECL_UINT64(parts, 1, bytes);
  char* a = array;
  for (i = 0, j = (parts-1) & flip; i < parts; i++, j += 1+2*flip) {
    REPACK_INIT_UINT64(j, counts[j], a);
    a += counts[j] * bytes;
  }

  for (i = 0; i < parts; i++)
    while (! REPACK_EMPTY_UINT64(i)) {
      uint64_t* q = t[i];
      do {
        x = q[field.word] & field.mask;
        k = 0;
        for (j = parts >> 1; j != 0; j >>= 1)
          if (splitters[k+j] <= x)
            k += j;
        if (k == i)
          break;
        uint64_t* p = t[k];
        for (j = 0; j < w; j++)
          (x = p[j], p[j] = q[j], q[j] = x);
        REPACK_ADVANCE_UINT64(k);
      } while (1);
      REPACK_ADVANCE_UINT64(i);
    }
}

static splitter_exchange_f* const fullword_splitexes[6][4][4] = {
#loop Power = 1,6
  { { &splitex##Power##_w0_of_1w, NULL, NULL, NULL },
    { &splitex##Power##_w0_of_2w, &splitex##Power##_w1_of_2w, NULL, NULL },
    { &splitex##Power##_w0_of_3w, &splitex##Power##_w1_of_3w, &splitex##Power##_w2_of_3w, NULL },
    { &splitex##Power##_w0_of_4w, &splitex##Power##_w1_of_4w, &splitex##Power##_w2_of_4w, &splitex##Power##_w3_of_4w } },
#endloop
};

splitter_exchange_f*
usort_codelet_splitter_exchange(const usort_task_t* task, usort_splitfield_t split)
{
  if (!(task->s_item & 7) && task->s_item <= 32 &&
      split.power > 0 && split.power <= 6 && !(task->flags & USORT_GENERIC))
    return fullword_splitexes[split.power - 1][task->n_words - 1][split.word];
  return (task->s_item & 7) ? &splitex_messy : &splitex_tidy;
}
