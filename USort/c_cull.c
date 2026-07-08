// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Codelets for eliminating items whose keys are unique.


#include <assert.h>
#include "private.h"
#include "lowlevel_x.h"

// Appropriate prefetching for hash table access
#define PREFETCH(a)
#define PREDIST 0


#defcases (Type,Key) = (1w,w0),(2w,w0),(2w,w1),(3w,w0),(3w,w1),(3w,w2),(4w,w0),(4w,w1),(4w,w2),(4w,w3)

static int64_t
cull_##Key##_of_##Type(int64_t n, usort_bitfield_t field, void* source,
                       uint64_t* restrict ht, uint32_t* restrict dupes, void* target,
                       size_t s_item)
{
  const int64_t low = field.low & 63;
  const uint64_t m = _maskr(field.span - 6);
  item_##Type##_t * restrict s = source;
  item_##Type##_t * restrict t = target;
  int64_t i, j;
  uint64_t k, bit;

  // Arrange for dupes[0:j-1] to contain at least one copy of each
  // duplicate key, and for each unique key to have its hashtable bit set
  j = 0;
  for (i = 0; i < n - PREDIST; i++) {
    PREFETCH(ht + (KEY_##Key(s[i+PREDIST]) >> low+6 & m));
    k = KEY_##Key(s[i]) >> low;
    dupes[j] = (uint32_t) k;
    bit = UINT64_C(1) << (k & 63);
    if (ht[k>>6 & m] & bit)
      j++;
    ht[k>>6 & m] ^= bit;
  }
#if PREDIST > 0
  for (; i < n; i++) {
    k = KEY_##Key(s[i]) >> low;
    dupes[j] = (uint32_t) k;
    bit = UINT64_C(1) << (k & 63);
    if (ht[k>>6 & m] & bit)
      j++;
    ht[k>>6 & m] ^= bit;
  }
#endif

  // Clear the hashtable bits corresponding to duplicate keys
  for (i = 0; i < j; i++) {
    k = (uint64_t) dupes[i];
    ht[k>>6 & m] &= ~(UINT64_C(1) << (k & 63));
  }

  // Copy those items whose hashtable bit is clear
  j = 0;
  for (i = 0; i < n - PREDIST; i++) {
    PREFETCH(ht + (KEY_##Key(s[i+PREDIST]) >> low+6 & m));
    k = KEY_##Key(s[i]) >> low;
    if (!(ht[k>>6 & m] & (UINT64_C(1) << (k & 63))))
      t[j++] = s[i];
  }
#if PREDIST > 0
  for (; i < n; i++) {
    k = KEY_##Key(s[i]) >> low;
    if ( !(ht[k>>6 & m] & (UINT64_C(1) << (k & 63))) )
      t[j++] = s[i];
  }
#endif
  return j;
}

#endcases


static int64_t
cull_generic(int64_t n, usort_bitfield_t field, void* source,
             uint64_t* restrict ht, uint32_t* restrict dupes, void* target,
             size_t s_item)
{
  const int64_t word = field.low >> 6;
  const int64_t low = field.low & 63;
  const uint64_t m = _maskr(field.span - 6);
  int64_t i, j, v, nn;
  uint64_t k, bit;

  j = 0; nn = n;
  GETKEY_UINT64(nn, s_item, word, source,
    { 
      k = x >> low;
      dupes[j] = (uint32_t) k;
      bit = UINT64_C(1) << (k & 63);
      if (ht[k>>6 & m] & bit)
        j++;
      ht[k>>6 & m] ^= bit;
    })

  for (i = 0; i < j; i++) {
    k = (uint64_t) dupes[i];
    ht[k>>6 & m] &= ~(UINT64_C(1) << (k & 63));
  }

  j = 0; nn = n;
  PACK_DECL_UINT64(1, n, s_item);
  PACK_INIT_UINT64(0, target);
  UNPACK_UINT64(nn, s_item, source,
    {
      k = s[word] >> low;
      if ( !(ht[k>>6 & m] & (UINT64_C(1) << (k & 63))) ) {
        for (v = 0; v < _outwords; v++)
          t[0][v] = s[v];
        j++;
        PACK_ADVANCE_UINT64(0);
      }
    });
  PACK_FINISH_UINT64(0);
  return j;
}


// Codelet dispatch

static cull_uniques_f* const word_culls[4][4] =
  { { &cull_w0_of_1w, NULL, NULL, NULL },
    { &cull_w0_of_2w, &cull_w1_of_2w, NULL, NULL },
    { &cull_w0_of_3w, &cull_w1_of_3w, &cull_w2_of_3w, NULL },
    { &cull_w0_of_4w, &cull_w1_of_4w, &cull_w2_of_4w, &cull_w3_of_4w } };

cull_uniques_f*
usort_codelet_cull_uniques(const usort_task_t* task, usort_bitfield_t field)
{
  if (field.span < 6 || field.span > 32)
    return NULL;
  if (task->s_item <= 32 && (task->s_item & 7) == 0
      && !(task->flags & USORT_GENERIC))
    return word_culls[task->n_words - 1][field.low >> 6];
  return &cull_generic;
}
