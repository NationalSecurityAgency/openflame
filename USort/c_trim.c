// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Codelets for decapitating items and packing the results.


#include <assert.h>
#include "private.h"
#include "lowlevel_x.h"

#defcases (Words,Bytes) = (1,1),(1,2),(1,3),(1,4),(1,5),(1,6),(1,7),(2,1),(2,2),(2,3),(2,4),(2,5),(2,6),(2,7),(3,2),(3,4),(3,6),(4,4)
# calc (Size,Last,Cuts) = (8*(Words-1) + Bytes, Words-1, 8>>(!(Bytes&1)+!(Bytes&3)))
#  defcases Extra = 0, 1

static inline void
edge##Extra##_##Size##b(void* t, const uint64_t* s, size_t s_head)
{
#if BIGEND
  memcpy(t, (char*)s + s_head, Size);
#else
  if (s_head == 8)
    memcpy(t, &s[1], Size);
  else {
    size_t s_tail = Bytes + s_head - 8*Extra;
    uint64_t x[Words];
#loop k = 0, Words
    uint64_t s##k = (k < Words || Extra) ? s[k] : 0;
#endloop
#calc k = Words+Extra-1
    s##k <<= 8*(8-s_tail);
#endcalc
#loop k = 0, Words-1
# calc kk = k+1
    x[k] = (s##k << 8*s_head) | (s##kk >> 8*(8-s_head));
# endcalc
#endloop
    x[Words-1] >>= 8*(8-Bytes);
    memcpy(t, x, Size);
  }
#endif
}

static void
trim##Extra##_##Size##b(int64_t n, size_t s_head, void* source, void* target, size_t s_item)
{
  uint64_t* s = source;
  uint8_t* t = target;
  for (; (intptr_t)t & 7 && n > 0; n--, s += Words+Extra, t += Size)
    edge##Extra##_##Size##b(t, s, s_head);

  size_t s_tail = Bytes + s_head - 8*Extra;
  int64_t n0 = n &~ (int64_t)(Cuts-1);
  n &= (Cuts-1);

  uint64_t* u = (uint64_t*) t;
  for (; n0 > 0; n0 -= Cuts, s += (Words+Extra)*Cuts, u += (Size*Cuts)/8) {
# loop k = 0, Words-1
    uint64_t s##k, x##k;
# endloop
    uint64_t s##Words, x;
    // uint64_t y;
# loop j = 0, Cuts-1

#  loop k = 0, Words+Extra-1
    s##k = s[j*(Words+Extra)+k];
#  endloop
#  if !Extra
    s##Words = 0;
#  endif
#  calc k = Words+Extra-1
    s##k = BIGEND ? s##k & _maskl(8*s_tail) : s##k << 8*(8-s_tail);
#  endcalc
#  loop k = 0, Words-1
#   calc kk = k+1
    x##k = (s##k << 8*s_head) | (s##kk >> 8*(8-s_head));
#   endcalc
#  endloop
#  if !BIGEND
    x##Last >>= 8*(8-Bytes);
#  endif

#  calc (i,b) = (j*Size >> 3, j*Size & 7)
#   if j == 0
#    loop k = 0, Words-2
    u[k] = x##k;
    // memcpy(t+8*k, &x##k, 8);
#    endloop
    x = x##Last;
#   else
#    loop k = 0, Words-2
    u[i+k] = x | HIGHER(x##k,b);
    // y = x | HIGHER(x##k,b);
    // memcpy(t+8*(i+k), &y, 8);
    x = LOWER(x##k,8-b);
#    endloop
    x |= HIGHER(x##Last,b);
#    if b + Bytes > 8
    u[i+Words-1] = x;
    // memcpy(t+8*(i+Words-1), &x, 8);
    x = LOWER(x##Last,8-b);
#    endif
#   endif
#  endcalc

# endloop
    u[(Size*Cuts)/8 - 1] = x;
    // memcpy(t + Size*Cuts - 8, &x, 8);
  }
  t = (uint8_t*) u;

  for (; n > 0; n--, s += Words+Extra, t += Size)
    edge##Extra##_##Size##b(t, s, s_head);
}

#  endcases
# endcalc
#endcases


/*** GENERIC CASE ***/

static void
shift_generic(int64_t n, size_t s_head, size_t s_item, uint64_t* source, uint64_t* target)
{
  assert(s_head > 0);
  int64_t units = (s_item + 7) >> 3;
  uint64_t mask = _maskr(8 + 8*(s_item-1 & 7));
  uint64_t x, y, k;

  if (s_head == 8) {
    for (; n > 0; n--, source += units+1, target += units)
      for (k = 0; k < units; k++)
        target[k] = source[k+1];
  }
  else if (units < (s_item + s_head + 7) >> 3) {
    size_t s_tail = (s_item + s_head) & 7;  // cannot be zero
    for (; n > 0; n--, source += units+1, target += units) {
      x = source[0];
      for (k = 1; k < units+1 - !BIGEND; k++) {
        y = source[k];
        target[k-1] = (x << 8*s_head) | (y >> 8*(8-s_head));
        x = y;
      }
#if !BIGEND
      y = source[units];
      target[units-1] = ((x << 8*s_tail) | (y & _maskr(8*s_tail))) & mask;
#endif
    }
  }
  else if (BIGEND || units > 1) {
    size_t s_tail = 1 + ((s_item + s_head - 1) & 7);  // can be eight
    for (; n > 0; n--, source += units, target += units) {
      x = source[0];
      for (k = 1; k < units - !BIGEND; k++) {
        y = source[k];
        target[k-1] = (x << 8*s_head) | (y >> 8*(8-s_head));
        x = y;
      }
#if !BIGEND
      k = units-1;  // no-op
      y = source[k];
      target[k-1] = (x << 8*s_head) | (y >> 8*(s_tail-s_head));
      target[k] = y & mask;
#else
      target[units-1] = x << 8*s_head;  // x is source[units-1]
#endif
    }
  }
  else
    for (int64_t i = 0; i < n; i++)
      target[i] = source[i] & mask;
}

// Remove s_head bytes from the beginning and s_tail bytes from the end.
// If s_tail > 0, then s_head + s_item + s_tail must be a multiple of 8.
static void
shorten_generic(int64_t n, size_t s_head, void* source, void* target,
                size_t s_item, size_t s_tail)
{
  const size_t s_input = s_head + s_item + s_tail;
  const usort_packer_t* unpacker = (s_input & 7 ? usort_codelet_packer(0, n, s_input) : NULL);
  const usort_packer_t* packer = (s_item & 7 ? usort_codelet_packer(0, n, s_item) : NULL);
  const uint64_t n_words = (s_input + 7) >> 3;
  const size_t capacity = (size_t)1 << 9 - FLOOR_LOG2(MIN(n_words,64));
  uint64_t buffer[capacity * n_words];

  while (n > 0) {
    int64_t n_items = MIN(n, capacity);
    if (unpacker)
      unpacker->unpack(n_items, source, buffer, s_input);
    else
      memcpy(buffer, source, n_items * n_words * sizeof(uint64_t));
    source = (char*)source + n_items * s_input;
    n -= n_items;

    shift_generic(n_items, s_head, s_item, buffer, (packer ? buffer : (uint64_t*)target));
    if (packer)
      packer->pack(n_items, buffer, target, s_item);
    target = (char*)target + n_items * s_item;
  }
}

static void
behead_generic(int64_t n, size_t s_head, void* source, void* target, size_t s_item)
{
  shorten_generic(n, s_head, source, target, s_item, 0);
}

static void
trim_generic(int64_t n, size_t s_head, void* source, void* target, size_t s_item)
{
  size_t s_tail = 7 - (s_head + s_item - 1 & 7);
  shorten_generic(n, s_head, source, target, s_item, s_tail);
}



/*** CODELET DISPATCH ***/

static trim_bytes_f* const trimmers[2][32] = {
#defcases Extra = 0, 1
  {
    NULL,               &trim##Extra##_1b,  &trim##Extra##_2b,  &trim##Extra##_3b,
    &trim##Extra##_4b,  &trim##Extra##_5b,  &trim##Extra##_6b,  &trim##Extra##_7b,
    NULL,               &trim##Extra##_9b,  &trim##Extra##_10b, &trim##Extra##_11b,
    &trim##Extra##_12b, &trim##Extra##_13b, &trim##Extra##_14b, &trim##Extra##_15b,
    NULL,               NULL,               &trim##Extra##_18b, NULL,
    &trim##Extra##_20b, NULL,               &trim##Extra##_22b, NULL,
    NULL,               NULL,               NULL,               NULL,
    &trim##Extra##_28b, NULL,               NULL,               NULL
  },
#endcases
};

trim_bytes_f*
usort_codelet_trim_bytes(const usort_task_t* task, size_t s_head, bool curtail)
{
  size_t s_output = task->s_output;
  curtail |= ((s_output + s_head) & 7) == 0;
  if (curtail) {
    bool extra = ((s_output & 7) + s_head > 8);
    if (task->s_item < 32 && !(task->flags & USORT_GENERIC) && s_head < 8
        && trimmers[extra][s_output] != NULL)
      return trimmers[extra][s_output];
    return &trim_generic;
  }
  else
    return &behead_generic;
}
