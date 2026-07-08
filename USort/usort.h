// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Declares the public API.  The official documentation is
// contained the file usort.pod and its siblings.


#ifndef USORT_H
#define USORT_H


/*** PRIMARY INTERFACE ***/

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

// Old binary options: don't change their values
#define USORT_UNIFORM      UINT64_C(0x00001)
#define USORT_BIGPAGES     UINT64_C(0x00002)
#define USORT_UNSTABLE     UINT64_C(0x00004)
#define USORT_PAREMASK     UINT64_C(0x00008)
#define USORT_KILLUNIQUES  UINT64_C(0x00010)
// New binary options: alphabetical order
#define USORT_AMPLETARGET  UINT64_C(0x00020)
#define USORT_COMPRESS     UINT64_C(0x00040)
#define USORT_DISJOINT     UINT64_C(0x00080)
#define USORT_DISTRIBUTE   UINT64_C(0x00100)
#define USORT_FASTADVICE   UINT64_C(0x00200)
#define USORT_FULLYALIGNED UINT64_C(0x00400)
#define USORT_OVERLAP      UINT64_C(0x00800)
#define USORT_PROFILE      UINT64_C(0x01000)
#define USORT_REVERSE      UINT64_C(0x02000)
#define USORT_STABLE       UINT64_C(0x04000)
#define USORT_STRICT       UINT64_C(0x08000)
// New bitfield-type options: 8 bits, 8 bits, and 12 bits
#define USORT_CLAMP(n,m)   ((n) < 0 ? 0 : (n) > (m) ? (m) : (n))
#define USORT_COUNTBITS(n) (UINT64_C(0x000000100000) * USORT_CLAMP(n,0xFF))
#define USORT_THUMBBITS(n) (UINT64_C(0x000010000000) * USORT_CLAMP(n,0xFF))
#define USORT_INDEXBITS(n) (UINT64_C(0x000010000000) * USORT_CLAMP(n,0xFF))
#define USORT_THREADS(n)   (UINT64_C(0x001000000000) * USORT_CLAMP(n,0xFFF))
// Expert options
#define USORT_FASTCOUNT    UINT64_C(0x1000000000000)
// Masks that describe the recognized options
#define USORT_KNOWNOPTIONS UINT64_C(0x1FFFFFFF0FFFF)
#define USORT_LEGACYFLAGS  UINT64_C(0x000000000001F)

enum usort_error_e {
  // Old error numbers: don't change these
  USORT_NONSENSE = -1,
  USORT_BADITEMSIZE = -2,
  USORT_BADALIGNMENT = -3,
  USORT_BADCOMPILE = -4,   // no longer used
  USORT_BADOPTION = -5,
  // New error numbers: alphabetical
  USORT_BADARRANGEMENT = -6,
  USORT_BADCOUNTBITS = -7,
  USORT_BADMASK = -8,
  USORT_BADSCRATCH = -9,
  USORT_BADSORTER = -10,
  USORT_BADTHREADS = -11,
  USORT_BADTHUMBBITS = -12,
  USORT_BADWARP = -13,
  USORT_CANNOTCOMPRESS = -14,
  USORT_CANNOTFIT = -15,
  USORT_NOCOUNTS = -16,
  USORT_NOLOOM = -17,
  USORT_OPTIONCONFLICT = -18,
  USORT_OUTOFMEMORY = -19,
  USORT_STRAYOPTION = -20,
  USORT_TOOFEWTHREADS = -21,
  USORT_TOOMANYITEMS = -22,
  USORT_UNIMPLEMENTED = -23,
  USORT_UNSUPPORTED = -24,
  USORT_ZEROMASK = -25,
  // Internal errors begin here
  USORT_BADPLAN = -30,
  USORT_BADTACTIC = -31,
  USORT_BADINDEXSTART = -32,
  USORT_BADINDEXEND = -33,
  USORT_INDEXDECREASE = -34,
  USORT_RECURSION = -35,
};

typedef struct usort_sorter usort_t;
typedef struct usort_sorter * usort_p;   // for backward compatibility

extern const char usort_version[];

int64_t
usort_create(int64_t        n_items,     // maximum number of items to sort
             size_t         s_item,      // bytes per item
             const uint64_t mask[],      // pointer to mask for all words
             size_t         s_scratch,   // bytes of scratch space to use
             uint64_t       options,     // option flags and bitfields (!)
             usort_t**      p_sorter);   // place to put the sorter

// A useful value for s_scratch
#define USORT_NOBOUND SIZE_MAX
// Some bounds.  Ideally, these should be platform-dependent.
#define USORT_MAXTHREADS    256
#define USORT_MAXCOUNTBITS  48
#define USORT_MAXINDEXBITS  48
#define USORT_MAXTHUMBBITS  48

void
usort_destroy(usort_t* sorter);

const char*
usort_error_string(int64_t error);

int64_t
usort_get_scratch_size(usort_t* sorter,
                       int64_t n_items);

void
usort_pack(int64_t n_items,
           size_t s_item,
           uint64_t* source,
           void* target);

void
usort_unpack(int64_t n_items,
             size_t s_item,
             void* source,
             uint64_t* target);

int64_t
usort_sort(usort_t* sorter,
           int64_t  n_items,
           void*    data,
           void*    scratch);

int64_t
usort_sort_expert(usort_t*       sorter,
                  int64_t        n_items,
                  const uint64_t counts[],
                  void*          data,
                  void*          output,
                  void*          scratch,
                  uint64_t       thumb_index[]);

void
usort_cleanup(void);


/*** LEGACY INTERFACE ***/

int64_t usort(uint64_t* x, int64_t n, int64_t lb, int64_t ub);
int64_t nusort(uint64_t* x, int64_t n, int64_t lb, int64_t ub);

// where
//     x[] = array of items (input and output)
//     n = number of items to be sorted (input)
//     lb,ub = lower and upper limits of the bitfield on which to sort
//         (input); the sort key comprises bits lb through ub inclusive,
//         where 0 means the lowest-order bit

int64_t usortx(void* x, int64_t n, size_t s, uint64_t m,
               void* y, size_t t, uint64_t flags);

// where
//     x, n = as above
//     s = size of items to sort; must be 4 or a multiple of 8 (input)
//     m = mask under which to sort (input); must be nonzero
//     y = pointer to scratch space (input); can be NULL
//     t = size of scratch space in bytes (input); can be 0
//     flags = logical OR of certain option values
//
// See the usortx documentation for more details.

#endif  // ndef USORT_H
