// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Codelets for packing and unpacking arrays of items
// whose size is not a multiple of 8 bytes.


#include <assert.h>
#include "private.h"
#include "lowlevel_x.h"

// Convention: j indexes unpacked array, i indexes packed array

#defcases (Words,Bytes) = (1,1),(1,2),(1,3),(1,4),(1,5),(1,6),(1,7),(2,1),(2,2),(2,3),(2,4),(2,5),(2,6),(2,7),(3,2),(3,4),(3,6),(4,4)
# calc (Size,Last,Cuts) = (8*(Words-1) + Bytes, Words-1, 8>>(!(Bytes&1)+!(Bytes&3)))

static void*
packa_##Size##b(int64_t n, void* source, void* target, size_t s_item)
{
  uint64_t* restrict s = source;
  uint64_t* restrict t = target;
  uint64_t m = BIGEND ? _maskl(8*Bytes) : _maskr(8*Bytes);
  for (; n > 0; n -= Cuts, s += Words*Cuts, t += (Size*Cuts)/8) {
    uint64_t x, y;
#loop k = 0, Words-2
    t[k] = s[k];
#endloop
    x = s[Words-1] & m;
#loop j = 1, Cuts-1
# calc (i,b) = (j*Size >> 3, j*Size & 7)
#  loop k = 0, Words-2
    y = s[Words*j+k];
    t[i+k] = x | HIGHER(y,b);
    x = LOWER(y,8-b);
#  endloop
    y = s[Words*j+Words-1] & m;
    x |= HIGHER(y,b);
#  if b + Bytes > 8
    t[i+Words-1] = x;
    x = LOWER(y,8-b);
#  endif
# endcalc
#endloop
    t[(Size*Cuts)/8 - 1] = x;
  }
  return t;
}

static void*
pack_##Size##b(int64_t n, void* source, void* target, size_t s_item)
{
  uint64_t* restrict s = source;
  uint8_t* restrict t = target;

#if Cuts > 2  
  for (; (intptr_t)t & 7 && n > 0; )
#else
  if ((intptr_t)t & 7 && n > 0)
#endif
    { memcpy(t, s, Size); n--, s += Words, t += Size; }
  int64_t n0 = n &~ (int64_t)(Cuts-1);
  if (n0 > 0)
    packa_##Size##b(n0, s, t, Size);
  t += Size * n0;
  if (n > n0) {
    s += Words * n0;
#if Cuts > 2
    for (n -= n0; n > 0; n--, s += Words, t += Size)
#endif
      memcpy(t, s, Size);
#if Cuts <= 2
    t += Size;
#endif
  }
  return t;
}

static void
unpacka_##Size##b(int64_t n, void* source, void* target, size_t s_item)
{
  uint64_t* restrict _unit = source;
  item_##Words##w_t* restrict t = target;
  UNPACK_ALIGNED_##Size##B_ITEM_##Words##W(n, { *(t++) = x; })
}

static void
unpack_##Size##b(int64_t n, void* source, void* target, size_t s_item)
{
  uint8_t* restrict s = source;
  uint64_t* restrict t = target;

#if Cuts > 2  
  for (; (intptr_t)s & 7 && n > 0; )
#else
  if ((intptr_t)s & 7 && n > 0)
#endif
    { t[Words-1] = 0; memcpy(t, s, Size); n--, s += Size; t += Words; }
  int64_t n0 = n &~ (int64_t)(Cuts-1);
  if (n0 > 0)
    unpacka_##Size##b(n0, s, t, Size);
  if (n > n0) {
    s += Size * n0;
    t += Words * n0;
#if Cuts > 2
    for (n -= n0; n > 0; n--, s += Size, t += Words)
#endif
      { t[Words-1] = 0; memcpy(t, s, Size); }
  }
}

static const usort_packer_t packer_##Size##b =
  { &pack_##Size##b, &packa_##Size##b, &unpack_##Size##b, &unpacka_##Size##b };

# endcalc
#endcases


// Generic codelets, not hopelessly inefficient

static void*
pack_generic(int64_t n, void* source, void* target, size_t s_item)
{
  uint64_t* restrict s = source;
  uint8_t* restrict t = target;
  int64_t units = (s_item + 7) >> 3;
  uint64_t m = BIGEND ? _maskl(8*(s_item & 7)) : _maskr(8*(s_item & 7));
  uint64_t j, k;

  for (; (intptr_t)t & 7 && n > 0; n--, s += units, t += s_item)
    memcpy(t, s, s_item);

  uint64_t cuts = 8 >> _trailz(s_item | 8);
  int64_t n0 = n &~ (cuts-1);
  n &= (cuts-1);
  {
    uint64_t* restrict u = (uint64_t*) t;
    for (; n0 > 0; n0 -= cuts) {
      uint64_t x, y, b;
      for (k = 0; k < units-1; k++)
        *(u++) = *(s++);
      x = *(s++) & m;
      b = 0;
      for (j = 1; j < cuts; j++) {
        b = (b + s_item) & 7;
        for (k = 0; k < units-1; k++) {
          y = *(s++);
          *(u++) = x | HIGHER(y,b);
          x = LOWER(y,8-b);
        }
        y = *(s++) & m;
        x |= HIGHER(y,b);
        if (b + (s_item & 7) > 8) {
          *(u++) = x;
          x = LOWER(y,8-b);
        }
      }
      *(u++) = x;
    }
    t = (uint8_t*) u;
  }

  for (; n > 0; n--, s += units, t += s_item)
    memcpy(t, s, s_item);
  return t;
}

static void
unpack_generic(int64_t n, void* source, void* target, size_t s_item)
{
  uint8_t* restrict s = source;
  uint64_t* restrict t = target;
  int64_t units = (s_item + 7) >> 3;
  uint64_t m = BIGEND ? _maskl(8*(s_item & 7)) : _maskr(8*(s_item & 7));
  uint64_t j, k;

  for (; (intptr_t)s & 7 && n > 0; n--, s += s_item, t += units) {
    t[units-1] = 0;
    memcpy(t, s, s_item);
  }

  uint64_t cuts = 8 >> _trailz(s_item | 8);
  int64_t n0 = n &~ (cuts-1);
  n &= (cuts-1);
  {
    uint64_t* restrict u = (uint64_t*) s;
    for (; n0 > 0; n0 -= cuts) {
      uint64_t x, y, b = 0;
      for (k = 0; k < units-1; k++)
        *(t++) = *(u++);
      y = *(u++);
      *(t++) = y & m;
      for (j = 1; j < cuts; j++) {
        b = (b + s_item) & 7;
        // y is the most recent word read; b of its bytes have been used
        x = LOWER(y, b);
        for (k = 0; k < units-1; k++) {
          y = *(u++);
          *(t++) = x | HIGHER(y,8-b);
          x = LOWER(y, b);
        }
        if (b + (s_item & 7) > 8) {
          y = *(u++);
          x |= HIGHER(y,8-b);
        }
        *(t++) = x & m;
      }
    }
    s = (uint8_t*) u;
  }

  for (; n > 0; n--, s += s_item, t += units) {
    t[units-1] = 0;
    memcpy(t, s, s_item);
  }
}

static const usort_packer_t packer_generic = 
  { &pack_generic, &pack_generic, &unpack_generic, &unpack_generic };


// Codelet dispatch

static const usort_packer_t* const packers[32] = {
  NULL, &packer_1b, &packer_2b, &packer_3b, &packer_4b, &packer_5b, &packer_6b, &packer_7b,
  NULL, &packer_9b, &packer_10b, &packer_11b, &packer_12b, &packer_13b, &packer_14b, &packer_15b,
  NULL, NULL, &packer_18b, NULL, &packer_20b, NULL, &packer_22b, NULL,
  NULL, NULL, NULL, NULL, &packer_28b, NULL, NULL, NULL
};

const usort_packer_t*
usort_codelet_packer(uint64_t flags, int64_t n_items, size_t s_item)
{
  if (s_item < 32 && !(flags & USORT_GENERIC) && packers[s_item] != NULL)
    return packers[s_item];
  return &packer_generic;
}


/*** HELPER FUNCTIONS FOR GENERIC TIDY/MESSY CODELETS ***/

int64_t
usort_unpack64_init(int64_t n, void* source, size_t s_item,
                    usort_instream64_t* stream, uint64_t* buffer)
{
  if ((s_item & 7) == 0) {
    stream->limit = (uint64_t*)source + n * (s_item >> 3);
    return n;
  }
  stream->packer = usort_codelet_packer(0, n, s_item);
  // The interesting question is how many items we must take
  // in order to align the source pointer.  Compute it stupidly.
  assert(usort_properly_aligned(source, s_item));
  int64_t count = 0;
  uint8_t* temp = source;
  for (; count < n && (intptr_t)temp & 7; temp += s_item)
    count++;
  stream->source = temp;
  stream->limit = buffer + count * ((s_item + 7) >> 3);
  if (count > 0)
    stream->packer->unpack(count, source, buffer, s_item);
  return count;
}

uint64_t*
usort_pack64_init(void* target, usort_outstream64_t* stream)
{
  size_t s_item = stream->s_item;
  if ((s_item & 7) == 0) {
    stream->limit = (uint64_t*)1;  // target will never equal this value
    return target;
  }
  assert(usort_properly_aligned(target, s_item));
  int64_t count = 0;
  uint8_t* temp = target;
  for (; (intptr_t)temp & 7; temp -= s_item)
    count++;
  stream->target = target;
  stream->count = stream->capacity - count;
  stream->start = stream->buffer + count * ((s_item + 7) >> 3);
  return stream->start;
}

uint64_t*
usort_repack64_init(int64_t n, void* target, const usort_packer_t* packer,
                    usort_outstream64_t* stream)
{
  size_t s_item = stream->s_item;
  if ((s_item & 7) == 0) {
    stream->limit = (uint64_t*)target + n * (s_item >> 3);
    stream->count = n;
    return target;
  }

  // Unpack as much as we can, leaving the target aligned or empty
  int64_t count;
  if (n < stream->capacity)
    count = n;
  else {
    count = stream->capacity;
    assert(usort_properly_aligned(target, s_item));
    for (uint8_t* temp = target; (intptr_t)temp & 7; temp -= s_item)
      count--;
  }
  stream->start = stream->limit - count * (s_item + 7 >> 3);
  packer->unpack(count, target, stream->start, s_item);
  stream->target = target;
  stream->count = count;
  stream->remain = n - count;
  return stream->start;
}

uint64_t*
usort_repack64_next(const usort_packer_t* packer, usort_outstream64_t* stream)
{
  size_t s_item = stream->s_item;
  if ((s_item & 7) == 0) {
    stream->count = 0;
    return NULL;
  }

  int64_t n = stream->count;
  packer->pack(n, stream->start, stream->target, s_item);
  stream->target += n * s_item;

  if (stream->remain == 0) {
    stream->count = 0;
    return NULL;
  }

  bool partial = (stream->remain < stream->capacity);
  n = (partial ? stream->remain : stream->capacity);
  if (partial)
    stream->limit = stream->buffer + n * (s_item + 7 >> 3);
  stream->remain -= n;
  stream->count = n;
  (*(partial ? &packer->unpack : &packer->unpack_aligned))
    (n, stream->target, stream->buffer, s_item);
  stream->start = stream->buffer;
  return stream->start;
}
