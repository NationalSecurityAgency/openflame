// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Codelets for extracting a random sample of keys from
// an array of items.

#include "private.h"
#include "lowlevel_x.h"

static void
sample_generic(int64_t n, void* array, usort_splitfield_t field,
               int excess, brand_t* prng, uint64_t* restrict sample, size_t s)
{
  const int64_t shift = field.power + excess;
  const int64_t n_sample = INT64_C(1) << shift;
  const int64_t n_coins = FLOOR_LOG2(2*n-1) - shift;
  const uint64_t m_coins = (UINT64_C(1) << n_coins) - 1;

  // Divide the array into n_sample intervals: the ith interval
  // is [(i * n) / n_sample, ((i+1) * n) / n_sample)
  int64_t i, j;
  uint64_t bottom = 0, product = 0;
  uint8_t* p = (uint8_t*)array + 8 * field.word;
  const uint8_t* limit = (uint8_t*)array + n * s;
  for (i = 0; i < n_sample; i++) {
    product += n;
    uint64_t top = product >> shift;
    do 
      j = bottom + (brand(prng) & m_coins);
    while (j >= top);
    uint8_t* q = p + j * s;
    if (q + 8 <= limit)
      sample[i] = ULOAD64(q) & field.mask;
    else {
      uint64_t x = 0;
      memcpy(&x, q, s - 8 * field.word);
      sample[i] = x & field.mask;
    }
    bottom = top;
  }
}


sample_splitfield_f*
usort_codelet_sample_splitfield(const usort_task_t* task, usort_splitfield_t split)
{
  return &sample_generic;
}
