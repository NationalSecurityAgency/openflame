// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Codelets for filling in a thumb index.

#include "private.h"
#include "lowlevel_x.h"

#defcases (Dir,Op) = (inc,NOOP), (dec,FLIP)
static void
index_across_4_##Dir(int64_t n, void* array, usort_bitfield_t field,
                     uint64_t first, uint64_t last, uint64_t* restrict thumb,
                     ssize_t s)
{
  s = (s < 0) ? -s : s;
  int64_t shift = field.low & 63;
  uint64_t mask = (UINT64_C(1) << field.span) - 1;
  uint32_t* restrict p = (uint32_t*)array + 2*(field.low >> 6);
  uint64_t offset = thumb[first];
  int64_t i = 0;
  for (uint64_t x = first; x <= last; x++) {
    for (; i < n && (Op(BUILD(p) >> shift) & mask) < x; i++, p += s>>2)
      ;
    thumb[x] = i + offset;
  }
}

static void
index_within_4_##Dir(int64_t n, void* array, usort_bitfield_t field,
                     uint64_t first, uint64_t last, uint64_t* restrict thumb,
                     ssize_t s)
{
  s = (s < 0) ? -s : s;
  int64_t shift = field.low & 63;
  uint32_t mask = (UINT32_C(1) << field.span) - 1;
  uint32_t* restrict p = (uint32_t*)array + ((field.low >> 5) ^ BIGEND);
  uint64_t offset = thumb[first];
  int64_t i = 0;
  for (uint32_t x = first; x <= (uint32_t)last; x++) {
    for (; i < n && (Op(*p >> shift) & mask) < x; i++, p += s>>2)
      ;
    thumb[x] = i + offset;
  }
}

static void
index_within_8_##Dir(int64_t n, void* array, usort_bitfield_t field,
                     uint64_t first, uint64_t last, uint64_t* restrict thumb,
                     ssize_t s)
{
  s = (s < 0) ? -s : s;
  int64_t shift = field.low & 63;
  uint64_t mask = (UINT64_C(1) << field.span) - 1;
  uint64_t* restrict p = (uint64_t*)array + (field.low >> 6);
  uint64_t offset = thumb[first];
  int64_t i = 0;
  for (uint64_t x = first; x <= last; x++) {
    for (; i < n && (Op(*p >> shift) & mask) < x; i++, p += s>>3)
      ;
    thumb[x] = i + offset;
  }
}
#endcases

static build_index_f*
select_codelet(ssize_t s, bool across)
{
  if ((s & 7) == 0)
    return (s < 0) ? &index_within_8_dec : &index_within_8_inc;
  else if (across)
    return (s < 0) ? &index_across_4_dec : &index_across_4_inc;
  else
    return (s < 0) ? &index_within_4_dec : &index_within_4_inc;
}

static void
index_generic(int64_t n, void* array, usort_bitfield_t field,
              uint64_t first, uint64_t last, uint64_t* restrict thumb,
              ssize_t s)
{
  if (first > last)
    return;
  uint64_t flip = (int64_t)s >> 63;
  s = (s < 0) ? -s : s;
  int64_t shift = field.low & 63;
  uint64_t mask = (UINT64_C(1) << field.span) - 1;
  uint64_t offset = thumb[first];
  int64_t i = 0;
  uint64_t k = first;
  GETKEY_UINT64(n, s, field.low >> 6, array, {
      uint64_t y = (x >> shift ^ flip) & mask;
      for (; k <= y; k++) {
        thumb[k] = i + offset;
        if (k == last) return;
      }
      i++;
    });
  while (k <= last)
    thumb[k++] = i + offset;
}

build_index_f*
usort_codelet_build_index(const usort_task_t* task, usort_bitfield_t field)
{
  if ((task->flags & USORT_GENERIC) || (task->s_item & 3))
    return &index_generic;
  bool across = !(field.low & 32) && ((field.low + field.span - 1) & 32);
  return select_codelet(codelet_info(task), across);
}
