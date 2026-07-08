// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Functions to support correctness testing.


#include <assert.h>
#include <string.h>
#include "private.h"

// Macro to make a uint64_t out of consecutive uint32_t values in memory
#ifdef M64_BIG_ENDIAN
# define PAIR(X,Y) ((uint64_t)(X) << 32 | (uint64_t)(Y))
#else
# define PAIR(X,Y) ((uint64_t)(Y) << 32 | (uint64_t)(X))
#endif


/*** FILLING MEMORY WITH RANDOM BITS ***/

static void
scribble_aligned(int64_t n, uint64_t array[], brand_t* prng, bool bias)
{
  if (!bias)
    for (int64_t i = 0; i < n; i++)
      array[i] = brand(prng);
  else {
    // Bias half the bits with bulge 1/2, half with bulge -1/2.
    uint64_t pattern = brand(prng);
    for (int64_t i = 0; i < n; i++)
      array[i] = (brand(prng) & brand(prng)) ^ pattern;
  }
}

static void
Scribble_Aligned(int64_t n, uint64_t array[], uint64_t seed, bool bias)
{
  uint64_t id = loom_thread_id();
  uint64_t ws = loom_warp_size();
  uint64_t lo = (n * id) / ws;
  uint64_t hi = (n * (id+1)) / ws;
  brand_t state;
  brand_init(&state, seed + id);
  scribble_aligned(hi - lo, array + lo, &state, bias);
}
LOOMIFY_PARALLEL(static, Scribble_Aligned,
                 int64_t, n, uint64_t*, array, uint64_t, seed, bool, bias)

void
usort_scribble(size_t s, void* array, brand_t* prng, bool bias)
{
  uint8_t* bottom = array;
  uint8_t* top = bottom + s;
  if (prng == NULL)
    prng = usort_get_prng(NULL);

  // Fill in partial words if necessary
  uint64_t word = brand(prng);
  while (((intptr_t)bottom & 7) && bottom < top)
    *bottom++ = word & 0xFF, word >>= 8;
  word = brand(prng);
  while (((intptr_t)top & 7) && bottom < top)
    *--top = word & 0xFF, word >>= 8;
  if (bottom == top)
    return;

  int64_t n_words = (top - bottom) >> 3;
  int n_threads = loom_exists() ? loom_warp_size() : 1;
  if ((n_words >> 16) && n_threads > 1) {
    uint64_t seed = brand(prng);
    loom_enqueue_parallel(n_threads, LOOM_TASK(Scribble_Aligned,
                                               n_words, (uint64_t*)bottom, seed, bias));
    loom_wait();
  }
  else
    scribble_aligned(n_words, (uint64_t*)bottom, prng, bias);
}


/*** CHECKSUMS ***/

static void
unpack_slowly(int64_t n, size_t s, void* source, uint64_t* target)
{
  size_t w = s+7 >> 3;
  for (int64_t i = 0; i < n; i++) {
    target[w-1] = 0;
    memcpy(target, source, s);
    source = (char*)source + s;
    target += w;
  }
}

void
usort_shift_slowly(int64_t n, size_t s_item, size_t s_head, uint64_t* array)
{
  size_t v = (s_item + s_head + 7) >> 3;
  size_t w = (s_item + 7) >> 3;
  uint64_t* s = array;
  uint64_t* t = array;
  for (int64_t i = 0; i < n; i++, s += v, t += w) {
    if (BIGEND || s_head == 8)
      memmove(t, (char*)s + s_head, 8 * w);
    else {
      s[v-1] <<= 8*(7-(s_item+s_head-1 & 7));
      for (int64_t k = 0; k < v-1; k++)
        t[k] = (s[k] << 8*s_head) | (s[k+1] >> 8*(8-s_head));
      t[v-1] = s[v-1] << 8*s_head;
      t[w-1] >>= 8*(7-(s_item-1 & 7));
    }
  }
}

uint64_t
usort_checksum(size_t s_item, int64_t n, void* array, size_t shift)
{
  size_t s = s_item;
  bool odd = (s_item % 8) != 0;
  if (odd) {
    size_t s_padded = (s+7 >> 3) * sizeof(uint64_t);
    uint64_t* unpacked = malloc(n * s_padded);
    unpack_slowly(n, s, array, unpacked);
    array = unpacked;
    s = s_padded;
  }

  if (shift) {
    if (!odd)
      array = memcpy(malloc(n * s), array, n * s);
    usort_shift_slowly(n, s_item - shift, shift, array);
    s = 8 * (s_item - shift + 7 >> 3);
  }

  assert((7 & s-1 & ~s & (intptr_t)array) == 0);
  uint64_t sum = 0;

  uint64_t* p = (uint64_t*) array;
  size_t w = s >> 3;
  for (int64_t i = 0; i < n; i++, p += w) {
    for (uint64_t j = 0; j < w; j++)
      sum += (2*j+1) * p[j];
  }

  if (odd || shift)
    free(array);

  return sum;
}


/*** TESTS FOR SORTEDNESS ***/

// Slow test for *p <= *q (or *p >= *q if reverse) under the given mask;
// works for all positive sizes
static bool 
usort_in_order(size_t s, void* p, void* q, uint64_t mask[], bool reverse)
{
  assert(s > 0);
  uint64_t flip = -(uint64_t)reverse;
  size_t w = (s + 7) >> 3;
  uint64_t xx[w], yy[w];
  // Make sure any padding is initialized identically
  xx[w-1] = yy[w-1] = 0;
  memcpy(xx, p, s);
  memcpy(yy, q, s);
  for (uint64_t i = 0; i < w; i++) {
    uint64_t x = (xx[i]^flip) & mask[i];
    uint64_t y = (yy[i]^flip) & mask[i];
    if (x != y)
      return (x < y);
  }
  return true;
}

int64_t
usort_unsorted(size_t s, int64_t n, void* array, const uint64_t mask[], bool reverse)
{
  bool odd = (s % 4) != 0;
  if (odd) {
    size_t s_round = (s+7 >> 3) * sizeof(uint64_t);
    uint64_t* unpacked = malloc(n * s_round);
    unpack_slowly(n, s, array, unpacked);
    array = unpacked;
    s = s_round;
  }      
  
  assert((7 & s-1 & ~s & (intptr_t)array) == 0);
  uint64_t flip = -(uint64_t)reverse;
  uint64_t x, y;
  int64_t i, j;

  if (s & 4) {
    size_t w = s >> 2;
    uint32_t* p = (uint32_t*) array;
    uint32_t* q = p + w;
    uint64_t m = mask[(w-1)/2];
    for (i = 0; i < n-1; i++, p+=w, q+=w) {
      bool ok = false;
      for (j = 0; j < (w-1)/2; j++) {
        x = (PAIR(p[2*j], p[2*j+1]) ^ flip) & mask[j];
        y = (PAIR(q[2*j], q[2*j+1]) ^ flip) & mask[j];
        if (x > y) return i+1;
        if (x < y) { ok = true; break; }
      }
      if (!ok) {
        x = (p[w-1] ^ flip) & m;
        y = (q[w-1] ^ flip) & m;
        if (x > y) return i+1;
      }
    }
  }
  else {
    size_t w = s >> 3;
    uint64_t* p = (uint64_t*) array;
    uint64_t* q = p + w;
    for (i = 0; i < n-1; i++, p+=w, q+=w)
      for (j = 0; j < w; j++) {
        x = (p[j] ^ flip) & mask[j];
        y = (q[j] ^ flip) & mask[j];
        if (x > y) return i+1;
        if (x < y) break;
      }
  }

  if (odd)
    free(array);
  return 0;
}


/*** CHECKING A THUMB INDEX ***/

// Extract the first n bits of the key from under the mask, and pack
// them into the low n bits of the return value (the rest being zero)
static uint64_t
extract_key(int n, size_t s, void* item, const uint64_t mask[])
{
  size_t w = (s + 7) >> 3;
  uint64_t x[w];
  x[w-1] = 0;
  memcpy(x, item, s);

  uint64_t key = 0;
  int64_t i = 0;
  uint64_t m = mask[i];
  for (; n > 0; n--) {
    while (m == 0) {
      m = mask[++i];
      assert(i < w);
    }
    int64_t bit = 63 - _leadz(m);
    key = (key << 1) | ((x[i] >> bit) & 1);
    m ^= UINT64_C(1) << bit;
  }
  return key;
}

int64_t
usort_check_index(int n_thumb, int n_valid, uint64_t thumb[],
                  size_t s_item, int64_t n_items, void* array,
                  const uint64_t mask[], bool reverse)
{
  if (thumb[0])
    return USORT_BADINDEXSTART;
  int64_t n_index = INT64_C(1) << n_thumb;
  if (thumb[n_index] != n_items)
    return USORT_BADINDEXEND;
  uint64_t flip = reverse ? _maskr(n_valid) : UINT64_C(0);
  uint64_t infer = _maskr(n_thumb) ^ _maskr(n_valid);

  int64_t oldi = 0;
  for (int64_t i = 1; i < n_index; i++) {
    if (thumb[i] > thumb[i+1] || thumb[i] > n_items) {
      printf("thumb[%ld]=%lu, thumb[%ld]=%lu\n", i, thumb[i], i+1, thumb[i+1]);
      return USORT_INDEXDECREASE;
    }
    int64_t j = thumb[i];
    uint64_t key_before = (j == 0) ? 0 :
      (extract_key(n_valid, s_item, (char*)array + s_item*(j-1), mask) ^ flip) | (oldi & infer);
    if (key_before >= i)
      return i;
    // Skip empty pockets because we can't deduce key_at
    if (thumb[i+1] == j)
      continue;
    uint64_t key_at = (j == n_items) ? UINT64_C(1) << n_valid :
      (extract_key(n_valid, s_item, (char*)array + s_item*j, mask) ^ flip) | (i & infer);
    if (key_at < i)
      return i;
    oldi = i;
  }
  return 0;
}


/*** PRINTING ***/

void
usort_array_print(size_t s, int64_t n, void* array)
{
  int64_t i, j;
  size_t w = (s + 7) >> 3;
  int extra = s & 7;
  uint64_t x[w];
  x[w-1] = 0;
  
  for (i = 0; i < n; i++) {
    printf("%" PRId64 ":", i);
    memcpy(x, (char*)array + s*i, s);
    for (j = 0; j < (s >> 3); j++)
      printf(" %016" PRIx64, x[j]);
    if (extra) {
      uint64_t partial = x[w-1];
#ifdef M64_BIG_ENDIAN
      partial >>= 8 * (8 - extra);
#endif
      printf(" %0*" PRIx64, 2*extra, partial);
    }
    printf("\n");
  }
}
