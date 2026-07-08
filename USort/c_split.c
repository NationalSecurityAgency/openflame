// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Codelets for partitioning based on splitters under a
// one-word mask.


#include <assert.h>
#include "private.h"
#include "lowlevel_x.h"

#loop Words = 1,4
#loop Power = 1,6
static void
split##Power##_w##Words(int64_t n, void* source, void** targets,
                        usort_splitfield_t field, const uint64_t* splitters, size_t bytes)
{
  assert(field.power == Power);
  assert(bytes == 8*Words);

  uint64_t* p = (uint64_t*) source;
  uint64_t** t = (uint64_t**) targets;

  const uint64_t top = splitters[1 << Power-1];
  uint64_t* restrict q;
  for (; n > 3; n -= 4, p += 4*Words) {
#loop J = 0,3
    uint64_t k##J = p[J*Words + field.word] & field.mask;
    uint64_t i##J = (k##J >= top) ? 1 << Power-1 : 0;
#endloop
#loop Depth = 2, Power
# loop J = 0,3
    i##J += (k##J >= splitters[i##J + (1 << Power-Depth)]) ? 1 << Power-Depth : 0;
# endloop
#endloop
#loop J = 0,3
    q = t[i##J];
    t[i##J] = q + Words;
# loop W = 0,Words-1
    q[W] = p[J*Words + W];
# endloop
#endloop    
  }    

  for (; n > 0; n--, p += Words) {
    uint64_t k = p[field.word] & field.mask;
    uint64_t i = 0;
    for (uint64_t j = 1 << Power-1; j != 0; j >>= 1)
      if (splitters[i+j] <= k)
        i += j;
    q = t[i];
    t[i] = q + Words;
# loop W = 0,Words-1
    q[W] = p[W];
# endloop
  }
}
#endloop
#endloop

enum { splitg = 0 };

static void
split_generic(int64_t n, void* source, void** targets,
              usort_splitfield_t field, const uint64_t* splitters, size_t bytes)
{
  const uint64_t w = (bytes + 7) >> 3;
  const uint64_t parts = UINT64_C(1) << field.power;
  uint64_t i, j, k;

  PACK_DECL_UINT64(1<<field.power, n, bytes);
  for (i = 0; i < parts; i++)
    PACK_INIT_UINT64(i, targets[i]);

  UNPACK_UINT64(n, bytes, source,
    {
      k = s[field.word] & field.mask;
      i = 0;
      for (j = parts >> 1; j != 0; j >>= 1)
        if (splitters[i+j] <= k)
          i += j;
      uint64_t* restrict q = t[i];
      for (j = 0; j < w; j++)
        q[j] = s[j];
      PACK_ADVANCE_UINT64(i);
    });

  for (i = 0; i < parts; i++)
    PACK_FINISH_UINT64(i);
}

static splitter_pass_f* const fullword_splitpasses[4][6] = {
#loop Words = 1,4
  {
# loop Power = 1,6
    &split##Power##_w##Words,
# endloop
  },
#endloop
};

splitter_pass_f*
usort_codelet_splitter_pass(const usort_task_t* task, usort_splitfield_t split,
                            bool expand)
{
  if (!(task->s_item & 7) && task->s_item <= 32 &&
      split.power > 0 && split.power <= 6 && !(task->flags & USORT_GENERIC))
    return fullword_splitpasses[task->n_words - 1][split.power - 1];
  return &split_generic;
}
