// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Codelets for making counts on a bitfield.

#include <assert.h>
#include "private.h"
#include "lowlevel_x.h"

// #define ACTIMER_MODULE_NAME c_count
// #include "actimer.h"


/*** COUNTING A BITFIELD ***/

static void
count_across_4(int64_t n, void* array, usort_bitfield_t field,
               uint64_t* restrict counts, size_t s)
{
  uint64_t mask = (UINT64_C(1) << field.span) - 1;
  for (int64_t i = 0; i <= mask; i++)
    counts[i] = 0;
  uint32_t* restrict p = (uint32_t*)array + 2*(field.low >> 6);
  int64_t shift = field.low & 63;
  for (; n > 0; n--, p += s>>2)
    counts[(BUILD(p) >> shift) & mask]++;
}

static void
count_within_4(int64_t n, void* array, usort_bitfield_t field,
               uint64_t* restrict counts, size_t s)
{
  uint32_t mask = (UINT32_C(1) << field.span) - 1;
  for (int64_t i = 0; i <= mask; i++)
    counts[i] = 0;
  uint32_t* restrict p = (uint32_t*)array + ((field.low >> 5) ^ BIGEND);
  int32_t shift = field.low & 31;
  for (; n > 0; n--, p += s>>2)
    counts[(*p >> shift) & mask]++;
}

static void
count_within_8(int64_t n, void* array, usort_bitfield_t field,
               uint64_t* restrict counts, size_t s)
{
  uint64_t mask = (UINT64_C(1) << field.span) - 1;
  for (int64_t i = 0; i <= mask; i++)
    counts[i] = 0;
  uint64_t* restrict p = (uint64_t*)array + (field.low >> 6);
  int64_t shift = field.low & 63;
  for (; n > 0; n--, p += s>>3)
    counts[(*p >> shift) & mask]++;
}

static void
count_generic(int64_t n, void* array, usort_bitfield_t field,
              uint64_t* restrict counts, size_t s)
{
  uint64_t mask = (UINT64_C(1) << field.span) - 1;
  for (int64_t i = 0; i <= mask; i++)
    counts[i] = 0;
  int64_t shift = field.low & 63;
  GETKEY_UINT64(n, s, field.low >> 6, array, { counts[(x >> shift) & mask]++; });
}

count_bitfield_f*
usort_codelet_count_bitfield(const usort_task_t* task, usort_bitfield_t field)
{
  if ((task->flags & USORT_GENERIC) || (task->s_item & 3))
    return &count_generic;
  if ((task->s_item & 7) == 0)
    return &count_within_8;
  if (!(field.low & 32) && ((field.low + field.span - 1) & 32))
    return &count_across_4;
  else
    return &count_within_4;
}


/*** COUNTING W.R.T. SPLITTERS ***/

#loop Power = 1,6
static void
csplit##Power##_within_8(int64_t n, void* array, usort_splitfield_t field,
                         const uint64_t* splitters, uint64_t* restrict counts, size_t s)
{
  assert(field.power == Power);
  for (int64_t i = 0; i < (1 << Power); i++)
    counts[i] = 0;
  // int64_t save_n = n;
  // actimer_start_named(Power, 0, "csplit##Power");
  size_t step = s >> 3;
  uint64_t* p = (uint64_t*)array + field.word;

  const uint64_t top = splitters[1 << Power-1];
  for (; n > 3; n -= 4, p += 4*step) {
#loop J = 0,3
    uint64_t k##J = p[J*step] & field.mask;
    uint64_t i##J = (k##J >= top) ? 1 << Power-1 : 0;
#endloop
#loop Depth = 2, Power
# loop J = 0,3
    i##J += (k##J >= splitters[i##J + (1 << Power-Depth)]) ? 1 << Power-Depth : 0;
# endloop
#endloop
#loop J = 0,3
    counts[i##J]++;
#endloop
  }
  for (; n > 0; n--, p += step) {
    uint64_t k = *p & field.mask;
    uint64_t i = 0;
    for (uint64_t j = 1 << Power-1; j != 0; j >>= 1)
      if (splitters[i+j] <= k)
        i += j;
    counts[i]++;
  }

  // actimer_stop(Power, 0, save_n);
}
#endloop

enum { csplitg = 0 };

static void
csplit_generic(int64_t n, void* array, usort_splitfield_t field,
               const uint64_t* splitters, uint64_t* restrict counts, size_t s)
{
  // int64_t save_n = n;
  // actimer_start(csplitg, 0);
  int64_t parts = INT64_C(1) << field.power;
  for (int64_t i = 0; i < parts; i++)
    counts[i] = 0;
  uint64_t i, j, k;
  GETKEY_UINT64(n, s, field.word, array, {
    k = x & field.mask;
    i = 0;
    for (j = parts >> 1; j != 0; j >>= 1)
      if (splitters[i+j] <= k)
        i += j;
    counts[i]++;
    })
    ;
  // actimer_stop(csplitg, 0, save_n);
}

static count_splitfield_f* const word_csplit[6] = {
  &csplit1_within_8, &csplit2_within_8, &csplit3_within_8,
  &csplit4_within_8, &csplit5_within_8, &csplit6_within_8
};

count_splitfield_f*
usort_codelet_count_splitfield(const usort_task_t* task, usort_splitfield_t split)
{
  if (!(task->s_item & 7) && split.power > 0 && split.power <= 6 &&
      !(task->flags & USORT_GENERIC))
    return word_csplit[split.power - 1];
  return &csplit_generic;
}
