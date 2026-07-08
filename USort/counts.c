// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: This file "counts.c" contains utility functions for
// manipulating arrays of counts: power-of-2-sized arrays of uint64_t
// values.  These functions do not touch the data to be sorted.

#include <inttypes.h>
#include "private.h"

PRIVATE void
counts_consolidate(int inspan, const uint64_t input[],
                   int outspan, uint64_t output[])
{
  int64_t i, j, k = inspan - outspan;
#ifcases k = 1, 2, 3, k
  for (i = 0; i < INT64_C(1) << outspan; i++) {
    uint64_t total = 0;
    for (j = 0; j < INT64_C(1) << k; j++)
      total += *(input++);
    *(output++) = total;
  }
#endcases
}

// Turn counts into partial sums.  If x is input and y is output, then
// y[0] = basis and for 0 < i < 2^span:
//    y[i] = basis + x[0] + ... + x[i-1]       if !reverse
//    y[i] = basis + x[~0] + ... + x[~(i-1)]   if reverse
// where ~i means (2^span)-1-i.  Requires that the arrays be disjoint.

static void
counts_to_sums(int span, const uint64_t* restrict input, bool reverse,
               uint64_t basis, uint64_t* restrict output)
{
  int64_t limit = INT64_C(1) << span;
  uint64_t total = basis;
  if (!reverse)
    for (int64_t i = 0; i < limit; i++) {
      output[i] = total;
      total += input[i];
    }
  else
    for (int64_t i = 0; i < limit; i++) {
      output[i] = total;
      total += input[limit-1-i];
    }
}

// Same as counts_to_sums(), but performs overwrites the input
// counts with the output sums.

static void
counts_to_sums_inplace(int span, bool reverse, uint64_t basis, uint64_t values[])
{
  int64_t i, limit = INT64_C(1) << span;
  uint64_t count, total = basis;
  if (!reverse)
    for (i = 0; i < limit; i++) {
      count = values[i];
      values[i] = total;
      total += count;
    }
  else {
    for (i = limit-1; i >= 0; i--) {
      count = values[i];
      values[i] = total;
      total += count;
    }
    for (i = 0; i < (limit >> 1); i++)
      SWAP(values[i], values[limit-1-i], count);
  }
}

PRIVATE void
counts_to_thumb(int span, const uint64_t counts[], bool reverse,
                int n_thumb, uint64_t thumb[])
{
  if (n_thumb <= 0 || thumb == NULL)
    return;
  uint64_t basis = thumb[0];
  if (n_thumb == span)
    counts_to_sums(span, counts, reverse, basis, thumb);
  else if (n_thumb < span) {
    counts_consolidate(span, counts, n_thumb, thumb);
    counts_to_sums_inplace(n_thumb, reverse, basis, thumb);
  }
}

PRIVATE void
counts_to_pointers(int span, const uint64_t* restrict counts,
                   size_t s_item, bool reverse, void* basis,
                   void** restrict pointers)
{
  char* p = basis;
  int64_t radix = INT64_C(1) << span;
  if (!reverse)
    for (int64_t i = 0; i < radix; i++)
      pointers[i] = p, p += s_item * counts[i];
  else
    for (int64_t j = radix-1; j >= 0; j--)
      pointers[j] = p, p += s_item * counts[j];
}

PRIVATE void
thumb_decimate(int inspan, uint64_t input[],
               int outspan, uint64_t output[])
{
  for (int64_t i = 0; i < (INT64_C(1) << outspan); i++)
    output[i] = input[i << (inspan - outspan)];
}

// Note that 'thumb' and 'counts' can be equal, so be careful
PRIVATE void
counts_from_thumb(int n_thumb, uint64_t *thumb, int64_t n,
                  bool reverse, int span, uint64_t *counts)
{
  if (span < n_thumb) {
    thumb_decimate(n_thumb, thumb, span, counts);
    thumb = counts;
  }
  int64_t limit = INT64_C(1) << span;
  uint64_t m;
  for (int64_t i = limit-1; i >= 0; i--)
    m = thumb[i], counts[i] = n - m, n = m;
  if (reverse)
    for (int64_t i = 0; i < (limit >> 1); i++)
      SWAP(counts[i], counts[limit-1-i], m);
}
