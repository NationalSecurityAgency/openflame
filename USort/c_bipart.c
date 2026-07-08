// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Codelets for partitioning an array in place on a bit.

#include "private.h"
#include "lowlevel_x.h"

#defcases (Dir,Low) = (inc,ZERO), (dec,NONZ)
# defcases (Type,Key) = (1w,w0),(2w,w0),(2w,w1),(3w,w0),(3w,w1),(3w,w2),(4w,w0),(4w,w1),(4w,w2),(4w,w3),(1h,h0),(3h,h0),(3h,h1),(3h,h2)

static int64_t
qpart_##Key##_of_##Type##_##Dir(int64_t n, void* array, uint64_t bit, ssize_t s)
{
  if (n == 0)
    return 0;
  int64_t i = 0, j = n-1;
  bit = UINT64_C(1) << (bit & 63);
  item_##Type##_t* a = array;

  // We must maintain the invariants 0 <= i < n and 0 <= j < n.
  while (i < n-1 && Low(KEY_##Key(a[i]) & bit)) i++;
  while (j > 0 && !Low(KEY_##Key(a[j]) & bit)) j--;
  // Now either i=j=0, or i=j=n-1, or i<j and after the first iteration
  // of the main loop we have Low(a[0].data[Iword] & bit) and
  // !Low(a[n-1].data[Iword] & bit).  This keeps i and j within bounds.

  while (i < j) {
    item_##Type##_t swap;
    while (Low(KEY_##Key(a[i]) & bit)) i++;
    while (!Low(KEY_##Key(a[j]) & bit)) j--;
    if (j <= i)
      break;
    swap = a[i], a[i] = a[j], a[j] = swap;
    i++, j--;
  }

  return j + Low(KEY_##Key(a[j]) & bit);
}

# endcases
#endcases


// Generic codelet can perhaps reduce to radix-exchange, as in usort 1.0
static int64_t
qpart_generic(int64_t n, void* array, uint64_t bit, ssize_t s)
{
  // This codelet doesn't exist yet
  return 0;
}


// Codelet dispatch

static inplace_bipartition_f* const word_qparts[2][4][4] = {
#defcases Dir = inc, dec
  { { &qpart_w0_of_1w_##Dir, NULL, NULL, NULL },
    { &qpart_w0_of_2w_##Dir, &qpart_w1_of_2w_##Dir, NULL, NULL },
    { &qpart_w0_of_3w_##Dir, &qpart_w1_of_3w_##Dir, &qpart_w2_of_3w_##Dir, NULL },
    { &qpart_w0_of_4w_##Dir, &qpart_w1_of_4w_##Dir, &qpart_w2_of_4w_##Dir, &qpart_w3_of_4w_##Dir } },
#endcases
};

static inplace_bipartition_f* const halfword_qparts[2][2][3] = {
#defcases Dir = inc, dec
  { { &qpart_h0_of_1h_##Dir, NULL, NULL },
    { &qpart_h0_of_3h_##Dir, &qpart_h1_of_3h_##Dir, &qpart_h2_of_3h_##Dir } },
#endcases
};

inplace_bipartition_f*
usort_codelet_inplace_bipartition(const usort_task_t* task, usort_bitfield_t field)
{
  if (task->s_item & 3)
    return NULL;
  if (task->s_item <= 32) {
    bool reverse = (task->flags & USORT_REVERSE);
    if (!(task->s_item & 7))
      return word_qparts[reverse][task->n_words - 1][field.low >> 6];
    if (task->s_item <= 12)
      return halfword_qparts[reverse][task->n_words - 1][(field.low >> 5) ^ BIGEND];
  }
  // Not yet possible: return &qpart_generic;
  return NULL;
}
