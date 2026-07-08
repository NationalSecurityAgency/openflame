// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Codelets for performing an uncounted radix pass from a
// collection of input buckets to a collection of output buckets,
// checking for overflow.

#include <assert.h>
#include "private.h"
#include "lowlevel_x.h"


#defcases (Type,Key) = (1w,w0),(2w,w0),(2w,w1),(3w,w0),(3w,w1),(3w,w2),(4w,w0),(4w,w1),(4w,w2),(4w,w3)

static int
upass_##Key##_of_##Type(int64_t oldspan, usort_bitfield_t field,
                        void** source, void** target, void* b0, void* b1,
                        ssize_t s)
{
  int64_t flip = (s < 0) ? _maskr(oldspan) : 0;
  int64_t shift = field.low & 63;
  uint64_t mask = (UINT64_C(1) << field.span) - 1;
  int64_t limit = INT64_C(1) << oldspan;
  item_##Type##_t * restrict p, *q, *t, x;
  item_##Type##_t** a = (item_##Type##_t**) target;
  // We are assuming that sizeof(void*) == sizeof(item_##Type##_t*)

  for (int64_t i = 0; i < limit; i++) {
    p = source[i ^ flip];
    q = source[limit + (i ^ flip)];
    for (; p < q; p++) {
      x = *p;
      t = a[KEY_##Key(x) >> shift & mask]++;
      *t = x;
      if (t == b0 || t == b1)
        return 1;
    }
  }
  return 0;
}

#endcases


static int
upass_generic(int64_t oldspan, usort_bitfield_t field,
              void** source, void** targets, void* b0, void* b1,
              ssize_t bytes)
{
  int64_t flip = (bytes < 0) ? _maskr(oldspan) : 0;
  bytes = (bytes < 0) ? -bytes : bytes;

  int64_t shift = field.low & 63;
  int64_t word = field.low >> 6;
  uint64_t m = (UINT64_C(1) << field.span) - 1;
  int64_t limit = INT64_C(1) << oldspan;
  uint64_t **a, *p, *q, *t, x;
  uint64_t w = (bytes + 7) >> 3;
  uint64_t i, j, k;

  // We are assuming that sizeof(void*) == sizeof(uint64_t*)
  a = (uint64_t**) targets;

  if ((bytes & 7) == 0) {
    // Tidy case
    for (i = 0; i < limit; i++) {
      p = source[i ^ flip];
      q = source[limit + (i ^ flip)];
      for (; p < q; p += w) {
        x = p[word];
        k = x >> shift & m;
        t = a[k];
        a[k] = t + w;
        for (j = 0; j < w; j++)
          t[j] = p[j];
        if (t == b0 || t == b1)
          return 1;
      }
    }
  }
  else {
    // Messy case: we should only have to expand one bucket
    assert(oldspan == 0);
    int64_t n = ((char*)source[1] - (char*)source[0]) / bytes;
    UNPACK_UINT64(n, bytes, source[0],
      {
        x = s[word];
        k = x >> shift & m;
        t = a[k];
        a[k] = t + w;
        for (j = 0; j < w; j++)
          t[j] = s[j];
        if (t == b0 || t == b1)
          return 1;
      });
  }
  return 0;
}


// Codelet dispatch

static radix_pass_countless_f* const word_upass[4][4] =
  { { &upass_w0_of_1w, NULL, NULL, NULL },
    { &upass_w0_of_2w, &upass_w1_of_2w, NULL, NULL },
    { &upass_w0_of_3w, &upass_w1_of_3w, &upass_w2_of_3w, NULL },
    { &upass_w0_of_4w, &upass_w1_of_4w, &upass_w2_of_4w, &upass_w3_of_4w } };

radix_pass_countless_f*
usort_codelet_radix_pass_countless(const usort_task_t* task, usort_bitfield_t field,
                                   bool expand)
{
  // If !expand, items must have been expanded already
  size_t s_item = expand ? task->s_item : 8 * task->n_words;
  if (s_item <= 32 && !(s_item & 7) && !(task->flags & USORT_GENERIC))
    return word_upass[task->n_words - 1][field.low >> 6];
  return &upass_generic;
}
