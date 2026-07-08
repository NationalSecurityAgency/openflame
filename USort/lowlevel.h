// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Typedefs and macros for dealing with small items, and
// especially for packing and unpacking arrays of odd-sized items.


#ifndef USORT_LOWLEVEL_H
#define USORT_LOWLEVEL_H

#include <inttypes.h>
#include <string.h>

// Define some structure types item_*_t
// and key extraction macros KEY_*

#loop Words = 1, 4, 1
typedef struct item_##Words##w {
#loop Iword = 0, Words-1, 1
  uint64_t w##Iword;
#endloop
} item_##Words##w_t;
#endloop

#loop Iword = 0, 3, 1
#define KEY_w##Iword(x) ((x).w##Iword)
#endloop

#loop Halfwords = 1, 7, 2
typedef struct item_##Halfwords##h {
#loop Hword = 0, Halfwords-1, 1
  uint32_t h##Hword;
#endloop
} item_##Halfwords##h_t;
#endloop

// The macros HIGHER(x,b) and LOWER(x,b) shift a value by b bytes in the
// direction that represents higher or lower addresses, respectively.

#if BIGEND

#define HIGHER(x,b) ((x) >> 8*(b))
#define LOWER(x,b) ((x) << 8*(b))
#define LOWMASK _maskl

#loop Hword = 0, 6, 2
#define KEY_h##Hword(x) ((uint64_t) (x).h##Hword << 32)
#endloop
#loop Hword = 1, 5, 2
#calc Iword = Hword - 1
#define KEY_h##Hword(x) ((uint64_t) (x).h##Hword)
#define KEY_h##Iword####Hword(x) ((uint64_t) (x).h##Iword << 32 | (x).h##Hword)
#endcalc
#endloop

#else

#define HIGHER(x,b) ((x) << 8*(b))
#define LOWER(x,b) ((x) >> 8*(b))
#define LOWMASK _maskr

#loop Hword = 0, 6, 2
#define KEY_h##Hword(x) ((uint64_t)((x).h##Hword))
#endloop
#loop Hword = 1, 5, 2
#calc Iword = Hword - 1
#define KEY_h##Hword(x) ((uint64_t)((x).h##Hword) << 32)
#define KEY_h##Iword####Hword(x) ((uint64_t)((x).h##Hword) << 32 | (x).h##Iword)
#endcalc
#endloop

#endif


// Useful macros

#define NOOP(x) (x)
#define FLIP(x) (~(x))
#define ZERO(x) (!(x))
#define NONZ(x) ((x)!=0)
#define BELOW(x,y) ((x) < (y))
#define ABOVE(x,y) ((x) > (y))
// Build a 64-bit value from a uint32_t*
#define BUILD(p) ((uint64_t) (p)[1^BIGEND] << 32 | (uint64_t) (p)[BIGEND])

// Load a 64-bit value from a uint8_t*
#ifdef __x86_64__
#define ULOAD64(p) (*(uint64_t*)(p))
#else
#define ULOAD64(p) unaligned_load_64(p)

// There are many ways to implement this function.  For instance
// on x86, one could use a SHRD instruction, or simply MOV from
// an unaligned address.
static inline uint64_t
unaligned_load_64(uint8_t* p)
{
  uint64_t* q = (uint64_t*)((intptr_t)p &~ 7);
  uint64_t shift = (intptr_t)p & 7;
  uint64_t low = q[0];
  uint64_t high = shift ? q[1] : UINT64_C(0);
  return LOWER(low,shift) | HIGHER(high,8-shift);
}
#endif


/*** UNPACKING AND PACKING: GENERIC CASE ***/

// We could do all of this with different units (uint64_t, __m128i, etc.)

// The macro GETKEY_UINT64(N,SIZE,W,SOURCE,BLOCK) iterates over the array
// SOURCE[] of N elements, each of SIZE bytes.  For each element, it
// extracts the Wth 64-bit word into the variable x of type uint64_t and
// executes BLOCK.  If SIZE < 8, only the SIZE bytes of x corresponding
// to low addresses are guaranteed to be valid.
//
// Restrictions: N must be a variable of type int64_t, SOURCE must be a
// value of type void* aligned to the largest power of 2 dividing
// Size|8, and BLOCK must be a compound statement containing no
// unparenthesized commas.  N will be modified.

#define GETKEY_UINT64(N,SIZE,W,SOURCE,BLOCK) \
  uint64_t _danger = (SIZE) < 8 ? 0x11112370 >> 4*(SIZE) & 7 : (SIZE) - 8*(W) < 8; \
  uint8_t* _source = (uint8_t*)(SOURCE) + 8*(W); \
  for (; N > _danger; N--, _source += (SIZE)) { \
    uint64_t x = ULOAD64(_source); \
    BLOCK \
  } \
  if (N > 0) { \
    size_t _size = (SIZE) - 8*(W); \
    uint64_t y = 0; \
    memcpy(&y, _source, N*_size); \
    for (; N > 0; N--, y = LOWER(y,_size)) { \
      uint64_t x = y; \
      BLOCK \
    } \
  }

// The macro UNPACK_UINT64(N,SIZE,SOURCE,BLOCK) iterates over the array
// SOURCE[] of N elements, each of SIZE bytes.  (SIZE can be 0 mod 8 or
// not.)  It unpacks each one if necessary, and executes BLOCK with the
// uint64_t* variable s pointing to the unpacked item.
//
// Restrictions: Same as GETKEY_UINT64.

typedef struct usort_instream64 {
  size_t capacity;
  const usort_packer_t* packer;
  uint8_t* source;
  uint64_t* limit;
} usort_instream64_t;

// Initialize the stream, find out how many items must be unpacked
// to align the source, unpack this many items (might be none), and
// return this number.
int64_t
usort_unpack64_init(int64_t n, void* source, size_t s_item,
                    usort_instream64_t* stream, uint64_t* buffer);

// Buffer capacity is a multiple of 8 and makes the buffer size between
// 4 KiB and 8 KiB unless each item is very large (over 1 KiB).

#define UNPACK_UINT64(N,SIZE,SOURCE,BLOCK) \
  const size_t _words = (SIZE) + 7 >> 3; \
  usort_instream64_t _stream; \
  _stream.capacity = (size_t)1 << 9 - FLOOR_LOG2(MIN(_words, 64)); \
  uint64_t _buffer[_stream.capacity * _words]; \
  uint64_t* s = ((SIZE) & 7) ? _buffer : (uint64_t*)(SOURCE); \
  N -= usort_unpack64_init(N, (SOURCE), (SIZE), &_stream, _buffer); \
  for (; ; s += _words) { \
    if (s >= _stream.limit) { \
      if (N <= 0) break; \
      bool _partial = (N < _stream.capacity); \
      int64_t _count = (_partial ? N : _stream.capacity); \
      (*(_partial ? _stream.packer->unpack : _stream.packer->unpack_aligned)) \
        (_count, _stream.source, _buffer, (SIZE)); \
      _stream.source += _count * (SIZE); \
      _stream.limit = _buffer + _count * _words; \
      s = _buffer; \
      N -= _count; \
    } \
    BLOCK \
  }

// The following macros PACK_*_UINT64(...) allow expanded items to be
// written into any fixed number of output buffers; they pack the items
// into target arrays as needed.  The uint64_t* value t[i] points to the
// next available position in the ith buffer.  All these macros except
// PACK_DECL_UINT64 expand to a single (do...while) statement.
//
// PACK_DECL_UINT64(K,N,SIZE) declares the structures needed for handling
// K streams of SIZE-byte items, whose total length is roughly N.  This
// macro expands to a sequence of statements.
//
// PACK_INIT_UINT64(I,TARGET) initializes the ith structure to have
// destination array TARGET.  Here TARGET must be a void* value aligned
// appropriately for SIZE.
//
// PACK_ADVANCE_UINT64(I) must be called after writing an item to
// the ith buffer.
//
// PACK_FINISH_UINT64(I) packs any remaining items from the ith buffer
// into the corresponding output stream.

typedef struct usort_outstream64 {
  size_t s_item;      // bytes per packed item
  int64_t capacity;   // buffer capacity
  uint64_t* buffer;   // lower edge of the buffer
  uint64_t* limit;    // upper edge of the buffer
  uint64_t* start;    // start of valid data in buffer
  int64_t count;      // number of valid items if full
  uint8_t* target;    // current target for packing
  int64_t remain;     // number of unseen items (if repacking)
} usort_outstream64_t;

// Initialize start, count, and target, given buffer and limit;
// return stream->start
uint64_t*
usort_pack64_init(void* target, usort_outstream64_t* stream);

#define PACK_DECL_UINT64(K,N,SIZE) \
  const size_t _bytes = (SIZE); \
  const size_t _outwords = _bytes + 7 >> 3; \
  const size_t _capacity = (size_t)1 << 9 - FLOOR_LOG2(MIN(_outwords,64)); \
  uint64_t _outbuf[K][_capacity * _outwords]; \
  usort_outstream64_t _streams[K]; \
  uint64_t* t[K]; \
  const usort_packer_t* _packer = NULL; \
  if (_bytes & 7) \
    _packer = usort_codelet_packer(0, (N), _bytes);

#define PACK_INIT_UINT64(I,TARGET)      \
  do { \
    _streams[(I)].s_item = _bytes; \
    _streams[(I)].capacity = _capacity; \
    _streams[(I)].buffer = &_outbuf[(I)][0]; \
    _streams[(I)].limit = &_outbuf[(I)+1][0]; \
    t[(I)] = usort_pack64_init((TARGET), &_streams[(I)]); \
  } while (0)

#define PACK_ADVANCE_UINT64(I) \
  do { \
    usort_outstream64_t* _out = _streams + (I); \
    if ((t[(I)] += _outwords) == _out->limit) { \
      bool _partial = (_out->start != _out->buffer); \
      _out->target = \
        (*(_partial ? _packer->pack : _packer->pack_aligned)) \
          (_out->count, _out->start, _out->target, _bytes); \
      _out->start = _out->buffer; \
      _out->count = _capacity; \
      t[(I)] = _out->buffer; \
    } \
  } while (0)

#define PACK_FINISH_UINT64(I) \
  do { \
    if (_bytes & 7) { \
      usort_outstream64_t* _out = _streams + (I); \
      int64_t _count = (uint32_t)(t[(I)] - _out->start) / (uint16_t)_outwords; \
      _packer->pack(_count, _out->start, _out->target, _bytes); \
    } \
  } while (0)


// Repacking macros are similar...

uint64_t*
usort_repack64_init(int64_t n, void* target, const usort_packer_t* packer,
                    usort_outstream64_t* stream);

uint64_t*
usort_repack64_next(const usort_packer_t* packer, usort_outstream64_t* stream);

#define REPACK_INIT_UINT64(I,N,ARRAY) \
  do { \
    _streams[(I)].s_item = _bytes; \
    _streams[(I)].buffer = &_outbuf[(I)][0]; \
    _streams[(I)].limit = &_outbuf[(I)+1][0]; \
    _streams[(I)].capacity = _capacity; \
    t[(I)] = usort_repack64_init((N), (ARRAY), _packer, &_streams[(I)]); \
  } while (0)

#define REPACK_EMPTY_UINT64(I) (_streams[(I)].count == 0)

#define REPACK_ADVANCE_UINT64(I) \
  do { \
    usort_outstream64_t* _out = _streams + (I); \
    if ((t[(I)] += _outwords) == _out->limit) \
      t[(I)] = usort_repack64_next(_packer, _out); \
  } while (0)        


/*** UNPACKING AND PACKING: SPECIFIC CASES ***/

// The macro UNPACK_<Size>B_UINT64(N,SOURCE,BLOCK) iterates over the
// packed array SOURCE[] of N elements, each of Size bytes.  It unpacks
// each one into uint64_t variables w0, w1, ..., w<Words-1> and then
// executes BLOCK.  Here Words = ceil(Size/8).
//
// The macro UNPACK_<Size>B_ITEM_<Words>W(N,SOURCE,BLOCK) is similar,
// but it unpacks each item into the structure x of type item_<Words>w_t.
//
// Restrictions: Same as UNPACK_UINT64.

#defcases (Words,Last,Size) = (1,0,8),(2,1,16),(3,2,24),(4,3,32)

#define UNPACK_##Size##B_UINT64(N,SOURCE,BLOCK) \
  { uint64_t* restrict _src = (SOURCE); \
    for (; N > 0; N--, _src += Words) { \
#loop k = 0, Words-1
      uint64_t w##k = _src[k]; \
#endloop
      BLOCK } }

#define UNPACK_##Size##B_ITEM_##Words##W(N,SOURCE,BLOCK) \
  { uint64_t* restrict _src = (SOURCE); \
    for (; N > 0; N--, _src += Words) { \
      item_##Words##w_t x; \
#loop k = 0, Words-1
      x.w##k = _src[k]; \
#endloop
      BLOCK } }

#define UNPACK_DECL_##Words##W_UINT64 \
#loop k = 0, Words-2
    uint64_t w##k; \
#endloop
    uint64_t w##Last;

#define UNPACK_DECL_##Words##W_ITEM_##Words##W \
    item_##Words##w_t x;

#endcases

#defcases (Words,Bytes) = (1,1),(1,2),(1,3),(1,4),(1,5),(1,6),(1,7),(2,1),(2,2),(2,3),(2,4),(2,5),(2,6),(2,7),(3,2),(3,4),(3,6),(4,4)
# calc (Size,Last,Cuts) = (8*(Words-1) + Bytes, Words-1, 8>>(!(Bytes&1)+!(Bytes&3)))

#define UNPACK_INNER_##Size##B_UINT64(N,BLOCK) \
  { \
    uint64_t _item[Words]; \
    _item[Last] = 0; \
    memcpy(_item, _src, Size); \
#loop k = 0, Words-1
    uint64_t w##k = _item[k]; \
#endloop
    BLOCK \
    N--; \
    _src += Size; \
  }

#define UNPACK_INNER_##Size##B_ITEM_##Words##W(N,BLOCK) \
  { \
    item_##Words##w_t x; \
    x.w##Last = 0; \
    memcpy(&x, _src, Size); \
    BLOCK \
    N--; \
    _src += Size; \
  }

#  defcases (Type,Item) = (UINT64,), (ITEM_##Words##W,x.)

#define UNPACK_ALIGNED_##Size##B_##Type(N,BLOCK) { \
    uint64_t _valid = LOWMASK(8*Bytes); \
    int64_t _n = N &~ (INT64_C(Cuts)-1); \
    N &= INT64_C(Cuts)-1; \
    for (; _n > 0; _n -= Cuts, _unit += (Size*Cuts)/8) { \
      uint64_t _x, _y; \
      UNPACK_DECL_##Words##W_##Type \
#loop k = 0, Words-2
      Item##w##k = _unit[k]; \
#endloop
      _y = _unit[Last]; \
      Item##w##Last = _y & _valid; \
      BLOCK \
#loop j = 1, Cuts-1
# calc (i,b) = (j*Size >> 3, j*Size & 7)
      _x = LOWER(_y,b); \
#  loop k = 0, Words-2
      _y = _unit[i+k+1]; \
      Item##w##k = _x | HIGHER(_y,8-b); \
      _x = LOWER(_y,b); \
#  endloop
#  loop Dummy = 1, (b + Bytes > 8)
      _y = _unit[i+Words]; \
      _x |= HIGHER(_y,8-b); \
#  endloop
      Item##w##Last = _x & _valid; \
      BLOCK \
# endcalc
#endloop
    } }

#define UNPACK_##Size##B_##Type(N,SOURCE,BLOCK) \
  { \
    uint8_t restrict * _src = (SOURCE); \
#loop Dummy = 1, (Cuts > 2)
    for (; (intptr_t)_src & 7 && N > 0; ) \
#endloop
#loop Dummy = 1, (Cuts <= 2)
    if ((intptr_t)_src & 7 && N > 0) \
#endloop
      UNPACK_INNER_##Size##B_##Type(N,BLOCK) \
    uint64_t* _unit = (uint64_t*) _src; \
    UNPACK_ALIGNED_##Size##B_##Type(N,BLOCK) \
    _src = (uint8_t*) _unit; \
#loop Dummy = 1, (Cuts > 2)
    for (; N > 0; ) \
#endloop
#loop Dummy = 1, (Cuts <= 2)
    if (N > 0) \
#endloop
      UNPACK_INNER_##Size##B_##Type(N,BLOCK) \
  }

#   endcases

# endcalc
#endcases

#endif  // USORT_LOWLEVEL_H
