// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Codelets for sorting an array that is short and/or
// nearly sorted already.  The same codelet handles the in-place,
// disjoint, and overlap cases.

#include "private.h"
#include "lowlevel_x.h"


// Codelets specialized for a mask that lives within one word
// or within two words in an integral-word type

#defcases (Dir,Order) = (inc,BELOW), (dec,ABOVE)

# defcases (Type,Key,Iword) = (1w,w0,0),(2w,w0,0),(2w,w1,1),(3w,w0,0),(3w,w1,1),(3w,w2,2),(4w,w0,0),(4w,w1,1),(4w,w2,2),(4w,w3,3),(1h,h0,0),(3h,h01,0),(5h,h01,0),(5h,h23,1),(7h,h01,0),(7h,h23,1),(7h,h45,2)

static void
isort_##Key##_of_##Type##_##Dir
(int64_t n, void* source, void* target, const uint64_t mask[], ssize_t z)
{
  int64_t i, j;
  uint64_t m = mask[Iword];
  item_##Type##_t* restrict s = source;
  item_##Type##_t* t = target;

  for (i = 0; i < n; i++) {
    item_##Type##_t x = s[i];
    for (j = i; j > 0 && Order(KEY_##Key(x) & m, KEY_##Key(t[j-1]) & m); j--)
      t[j] = t[j-1];
    t[j] = x;
  }
}

# endcases

# defcases Words = 2, 3, 4
#  loop Iword = 0, Words-2, 1
#  calc Jword = Iword + 1

static void
isort_w##Iword####Jword##_of_##Words##w_##Dir
(int64_t n, void* source, void* target, const uint64_t mask[], ssize_t z)
{
  int64_t i, j;
  uint64_t m0 = mask[Iword], m1 = mask[Jword];
  item_##Words##w_t* restrict s = source;
  item_##Words##w_t* t = target;

  for (i = 0; i < n; i++) {
    uint64_t x0, x1, y0, y1;
    item_##Words##w_t x = s[i];
    x0 = x.w##Iword & m0;
    x1 = x.w##Jword & m1;
    for (j = i; j > 0 && (y0 = t[j-1].w##Iword & m0,
                          y1 = t[j-1].w##Jword & m1,
                          Order(x0,y0) || (x0 == y0 && Order(x1,y1))); j--)
      t[j] = t[j-1];
    t[j] = x;
  }
}

#  endcalc
#  endloop
# endcases

#endcases


/*** GENERIC CODELETS ***/

// Return true iff the w-word item *q equals or precedes *p under the mask
static inline bool
in_order(uint64_t* q, uint64_t* p, int64_t w, const uint64_t mask[], uint64_t flip)
{
  int64_t k;
  uint64_t x = 0, y = 0;
  for (k = 0; k < w && (x = p[k] & mask[k],
                        y = q[k] & mask[k], x == y); k++)
    ;
  return (k == w || (x ^ flip) >= (y ^ flip));
}

// Here "start" is the index of the first item that might have to move.
static void
isort_tidy(int64_t start, int64_t n, void* source, void* target,
           const uint64_t mask[], size_t s, uint64_t flip)
{
  int64_t i, k;
  int64_t w = s >> 3;
  uint64_t* p = (uint64_t*)source + start * w;
  uint64_t* t = (uint64_t*)target + start * w;
  for (i = start; i < n; i++, p += w, t += w) {
    uint64_t* q;
    for (q = t; q > (uint64_t*)target; q -= w)
      if (in_order(q-w, p, w, mask, flip))
        break;
    if (q != p)
      for (k = 0; k < w; k++) {
        uint64_t x = p[k];
        for (uint64_t* r = t; r > q; r -= w)
          r[k] = r[k-w];
        q[k] = x;
      }
  }
}

static void
isort_messy(int64_t n, void* source, void* target,
            const uint64_t mask[], ssize_t bytes, uint64_t flip)
{
  const uint64_t words = (bytes + 7) >> 3;
  const usort_packer_t* packer = usort_codelet_packer(0, n, bytes);
  const int64_t capacity = (size_t)1 << 9 - FLOOR_LOG2(MIN(words, 8));
  // OPTME: By using buffer[-1] to hold 'lastitem', we could save one memcpy
  uint64_t buffer[capacity * words];
  int64_t content;
  uint64_t lastitem[words];

  // Repeat until no item has to move across boundaries
  bool sorted = false;
  for (char *s = source, *t = target; !sorted; s = target, t = target) {
    content = 0;
    for (int64_t i = 0; i < words; i++)
      lastitem[i] = flip;
    sorted = true;
    for (int64_t n_unsorted = n; n_unsorted > 0; ) {
      if (content == capacity) {
        // Pack the first 7/8 of the buffer into the target
        int64_t n_pack = capacity - (capacity >> 3);
        packer->pack(n_pack, buffer, t, bytes);
        t += n_pack * bytes;
        // Remember the last item packed, and shift the remaining 1/8
        // of the items to the start of the buffer
        memcpy(lastitem, buffer + n_pack * words - words, 8*words);
        memcpy(buffer, buffer + n_pack * words, capacity * words);
        content = capacity >> 3;
      }
      int64_t n_unpack = MIN(n_unsorted, capacity - content);
      packer->unpack(n_unpack, s, buffer + words * content, bytes);
      s += n_unpack * bytes;
      n_unsorted -= n_unpack;
      isort_tidy(content, n_unpack + content, buffer, buffer, mask, 8*words, flip);
      content += n_unpack;
      if (sorted)
        sorted = in_order(lastitem, buffer, words, mask, flip);
    }
    packer->pack(content, buffer, t, bytes);
  }
}

static void
isort_generic(int64_t n, void* source, void* target,
              const uint64_t mask[], ssize_t s)
{
  const uint64_t flip = (int64_t)s >> 63;
  s = (s < 0) ? -s : s;
  if ((s & 7) == 0)
    isort_tidy(0, n, source, target, mask, s, flip);
  else
    isort_messy(n, source, target, mask, s, flip);
}


/*** Codelet dispatch ***/

static near_sort_f* const onewordkey_isorts[2][4][4] = {
#defcases Dir = inc, dec
  { { &isort_w0_of_1w_##Dir, NULL, NULL, NULL },
    { &isort_w0_of_2w_##Dir, &isort_w1_of_2w_##Dir, NULL, NULL },
    { &isort_w0_of_3w_##Dir, &isort_w1_of_3w_##Dir, &isort_w2_of_3w_##Dir, NULL },
    { &isort_w0_of_4w_##Dir, &isort_w1_of_4w_##Dir, &isort_w2_of_4w_##Dir, &isort_w3_of_4w_##Dir } },
#endcases
};

static near_sort_f* const twowordkey_isorts[2][3][3] = {
#defcases Dir = inc, dec
  { { &isort_w01_of_2w_##Dir, NULL, NULL },
    { &isort_w01_of_3w_##Dir, &isort_w12_of_3w_##Dir, NULL },
    { &isort_w01_of_4w_##Dir, &isort_w12_of_4w_##Dir, &isort_w23_of_4w_##Dir } },
#endcases
};

static near_sort_f* const twohalfwordkey_isorts[2][3][3] = {
#defcases Dir = inc, dec
  { { &isort_h01_of_3h_##Dir, NULL, NULL },
    { &isort_h01_of_5h_##Dir, &isort_h23_of_5h_##Dir, NULL },
    { &isort_h01_of_7h_##Dir, &isort_h23_of_7h_##Dir, &isort_h45_of_7h_##Dir } },
#endcases
};

near_sort_f*
usort_codelet_near_sort(const usort_task_t* task, const uint64_t mask[])
{
  if (task->s_item <= 32 && (task->s_item & 3) == 0
      && !(task->flags & USORT_GENERIC)) {
    bool reverse = (task->flags & USORT_REVERSE);
    int w = task->n_words;
    int first, last;
    for (first = 0; first < w-1 && !mask[first]; first++) ;
    for (last = w-1; last > 0 && !mask[last]; last--) ;
    if ((task->s_item & 7) == 0) {
      if (last == first)
        return onewordkey_isorts[reverse][w-1][first];
      if (last == first+1)
        return twowordkey_isorts[reverse][w-2][first];
    }
    else {
      if (task->s_item == 4)
        return reverse ? &isort_h0_of_1h_dec : &isort_h0_of_1h_inc;
      if (last == first && last < w-1)
        return twohalfwordkey_isorts[reverse][w-2][first];
    }
  }
  return &isort_generic;
}
