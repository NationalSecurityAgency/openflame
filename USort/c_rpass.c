// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Codelets for performing a radix pass, either with or
// without counting the next radix.


#include <assert.h>
#ifdef __SSE2__
# include <xmmintrin.h>
# include <emmintrin.h>
#endif

#include "private.h"
#include "lowlevel_x.h"



// The caller is responsible for setting up the target pointers, and
// thus for dealing with the direction of sorting.

#define COUNTARGS usort_bitfield_t newfield, uint64_t counts[],
#defcases (Name,LongName,Count,ExtraArgs) = (rpass,radix_pass,0,), (rpassc,radix_pass_and_count,1,COUNTARGS)

# defcases (Type,Key) = (1w,w0),(2w,w0),(2w,w1),(3w,w0),(3w,w1),(3w,w2),(4w,w0),(4w,w1),(4w,w2),(4w,w3),(1h,h0),(3h,h01),(3h,h2),(5h,h01),(5h,h23),(5h,h4),(7h,h01),(7h,h23),(7h,h45),(7h,h6)

static void
Name##_##Key##_of_##Type(int64_t n, void* source, void** targets,
                         usort_bitfield_t field, ExtraArgs size_t s)
{
  int64_t shift = field.low & 63;
  uint64_t mask = (UINT64_C(1) << field.span) - 1;
  item_##Type##_t **a, *p, x;
  // We are assuming that sizeof(void*) == sizeof(item_##Type##_t*)
  a = (item_##Type##_t**) targets;

#if Count
  int64_t newshift = newfield.low & 63;
  uint64_t newmask = (UINT64_C(1) << newfield.span) - 1;
  for (uint64_t j = 0; j <= newmask; j++)
    counts[j] = 0;
#endif  

  // The most straightforward distribution method
  p = source;
  for (int64_t i = 0; i < n; i++) {
    x = p[i];
#if Count
    counts[KEY_##Key(x) >> newshift & newmask]++;
#endif
    *(a[KEY_##Key(x) >> shift & mask]++) = x;
  }
}

# endcases

# if defined(__SSE2__) && !Count
#  defcases (Type,Key,Dim) = (1w,w0,1),(2w,w0,2),(2w,w1,2),(3w,w0,3),(3w,w1,3),(3w,w2,3),(4w,w0,4),(4w,w1,4),(4w,w2,4),(4w,w3,4)

static void
rbypass_##Key##_of_##Type(int64_t n, void* source, void** targets,
                          usort_bitfield_t field, size_t s)
{
  const int64_t shift = field.low & 63;
  const uint64_t mask = (UINT64_C(1) << field.span) - 1;
  item_##Type##_t **a, *p, x;
  // We are assuming that sizeof(void*) == sizeof(item_##Type##_t*)
  a = (item_##Type##_t**) targets;

  // Allocate a bunch of buffers on the stack
  const size_t capacity = 1 << (8 - Dim + (Dim > 2));
  item_##Type##_t buffers[mask+1][capacity];
  uint64_t c[mask+1];
  for (uint64_t j = 0; j <= mask; j++)
    c[j] = 0;

  // Distribute into buffers, and watch for buffers filling up
  p = source;
  while (n > 0) {
    uint64_t j, k;
    do {
      x = *(p++);
      j = (KEY_##Key(x) >> shift) & mask;
      k = c[j];
      buffers[j][k] = x;
      c[j] = ++k;
    } while (--n > 0 && (k & capacity-1));
    // When a buffer fills up, or the input ends, flush all the buffers
    for (j = 0; j <= mask; j++) {
      // Using vectors doesn't seem to make any difference
      __m64* q = (__m64*) &buffers[j][0];
      __m64* t = (__m64*) a[j];
      uint64_t n_words = Dim * c[j];
      for (uint64_t i = 0; i < n_words; i++)
        _mm_stream_pi(&t[i], q[i]);
      a[j] += c[j];
      c[j] = 0;
    }
  }

  _mm_empty();
  _mm_mfence();
}

#  endcases
# endif

static void
Name##_generic(int64_t n, void* source, void** targets,
               usort_bitfield_t field, ExtraArgs size_t bytes)
{
  int64_t shift = field.low & 63;
  int64_t word = field.low >> 6;
  uint64_t mask = (UINT64_C(1) << field.span) - 1;
  uint64_t w = (bytes + 7) >> 3;
  uint64_t i, j, k;

#if Count
  int64_t newshift = newfield.low & 63;
  uint64_t newmask = (UINT64_C(1) << newfield.span) - 1;
  for (j = 0; j <= newmask; j++)
    counts[j] = 0;
#endif

  PACK_DECL_UINT64(1 << field.span, n, bytes);
  for (i = 0; i <= mask; i++)
    PACK_INIT_UINT64(i, targets[i]);

  UNPACK_UINT64(n, bytes, source,
    {
#if Count
      counts[s[word] >> newshift & newmask]++;
#endif
      k = s[word] >> shift & mask;
      uint64_t* restrict q = t[k];
      for (j = 0; j < w; j++)
        q[j] = s[j];
      PACK_ADVANCE_UINT64(k);
    });

  for (i = 0; i <= mask; i++)
    PACK_FINISH_UINT64(i);
}


// Codelet dispatch

static LongName##_f* const word_##Name[4][4] = {
  { &Name##_w0_of_1w, NULL, NULL, NULL },
  { &Name##_w0_of_2w, &Name##_w1_of_2w, NULL, NULL },
  { &Name##_w0_of_3w, &Name##_w1_of_3w, &Name##_w2_of_3w, NULL },
  { &Name##_w0_of_4w, &Name##_w1_of_4w, &Name##_w2_of_4w, &Name##_w3_of_4w }
};

static LongName##_f* const halfword_##Name[4][4] = {
  { &Name##_h0_of_1h, NULL, NULL, NULL },
  { &Name##_h01_of_3h, &Name##_h2_of_3h, NULL, NULL },
  { &Name##_h01_of_5h, &Name##_h23_of_5h, &Name##_h4_of_5h, NULL },
  { &Name##_h01_of_7h, &Name##_h23_of_7h, &Name##_h45_of_7h, &Name##_h6_of_7h }
};

#if defined(__SSE2__) && !Count
static LongName##_f* word_bypass[4][4] = {
  { &rbypass_w0_of_1w, NULL, NULL, NULL },
  { &rbypass_w0_of_2w, &rbypass_w1_of_2w, NULL, NULL },
  { &rbypass_w0_of_3w, &rbypass_w1_of_3w, &rbypass_w2_of_3w, NULL },
  { &rbypass_w0_of_4w, &rbypass_w1_of_4w, &rbypass_w2_of_4w, &rbypass_w3_of_4w }
};
#endif

LongName##_f*
usort_codelet_##LongName(const usort_task_t* task, usort_bitfield_t field,
                         bool expand)
{
  if (expand)
    return NULL;
  if (task->s_item <= 32 && !(task->s_item & 3) && !(task->flags & USORT_GENERIC)) {
    if (task->s_item & 4)
      return halfword_##Name[task->n_words - 1][field.low >> 6];
#if defined(__SSE2__) && !Count
    else if (task->x_items * task->s_item >= 2 * usort_cache_per_core())
      return word_bypass[task->n_words - 1][field.low >> 6];
#endif
    else
      return word_##Name[task->n_words - 1][field.low >> 6];
  }
  return &Name##_generic;
}

#endcases
