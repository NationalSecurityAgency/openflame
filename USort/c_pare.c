// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Codelets for determining which bits under the mask vary.


#include <assert.h>
#include "private.h"
#include "lowlevel_x.h"

#defcases Words = 1, 2, 3, 4

static void
pare_all_##Words##w(int64_t n, void* source, void* model, uint64_t mask[],
                    size_t s_item)
{
  item_##Words##w_t* s = source;
#loop Iword = 0, Words-1
  uint64_t m##Iword = ((uint64_t*)model)[Iword];
  uint64_t x##Iword = 0;
#endloop

  for (int64_t i = 0; i < n; i++) {
#loop Iword = 0, Words-1
    x##Iword |= s[i].w##Iword ^ m##Iword;
#endloop
  }

#loop Iword = 0, Words-1
  mask[Iword] &= x##Iword;
#endloop
}

#endcases


static void
pare_generic(int64_t n, void* source, void* model, uint64_t mask[], size_t s_item)
{
  const size_t w = (s_item + 7) >> 3;
  uint64_t x[w], m[w];
  memset(x, 0, 8*w);
  memcpy(m, model, s_item);

  UNPACK_UINT64(n, s_item, source,
    {
      for (int64_t j = 0; j < w; j++)
        x[j] |= s[j] ^ m[j];
    })

  for (int64_t j = 0; j < w; j++)
    mask[j] &= x[j];
}


static compare_mask_f* const word_pares[4] =
  { pare_all_1w, pare_all_2w, pare_all_3w, pare_all_4w };

compare_mask_f*
usort_codelet_compare_mask(const usort_task_t* task)
{
  if (!(task->s_item & 7) && task->n_words <= 4 && !(task->flags & USORT_GENERIC))
    return word_pares[task->n_words - 1];
  return &pare_generic;
}
