#include <inttypes.h>
#include <stdlib.h>

#include <micro64.h>
#include <bitops.h>

// Routines which will sort a structure on one key/record, optionally under a mask.
// For documentation see the man page, whose source is doc/multisort.pod.

#ifndef MS_SORTTYPE
#error "Must define MS_SORTTYPE"
#endif

// will be #defined and set to 1 iff comparison-based sorting is used, and the MS_COMPARE macro is available
#undef HAVE_MS_COMPARE

#ifndef MS_QUALIFIER  // user can set to "static" if desired
#define MS_QUALIFIER
#endif

#ifndef MS_SHORT_THRESH
#define MS_SHORT_THRESH 48L
#endif

#define MS_CONCAT1(X,Y)  MS_CONCAT2(X,Y)
#define MS_CONCAT2(X,Y)  X ## _ ## Y
#undef  MS_SSORT
#define MS_SSORT MS_CONCAT1(ms_shortsort, MS_SORTTYPE)
#undef  MS_SORT
#define MS_SORT  MS_CONCAT1(ms_sort, MS_SORTTYPE)

// preferred way to ask for comparison-based sort is to #define MS_COMPARE
// old way to do it is to #define MS_SORTKEYTYPE
#if defined(MS_COMPARE) || defined(MS_SORTKEYTYPE)

#ifndef MS_COMPARE  // backwards-compatibility
#  ifdef MS_SORTKEY
#    define MS_COMPARE(A,B)  (((A).MS_SORTKEY) < ((B).MS_SORTKEY))  // user-specified key
#else
#    define MS_COMPARE(A,B)  (((A).key) < ((B).key))  // implicit/default key
#  endif
#endif

#define HAVE_MS_COMPARE 1

// sorts short arrays
// uses insertion sort in this version

MS_QUALIFIER
void   MS_SSORT         (MS_SORTTYPE *arr, int64_t len)

{
  if (len <= 1)
    return;
  
  int64_t i, j;
  
  for (i = 1; i < len; i++) {
    MS_SORTTYPE ins = arr[i];
    
    for (j = i; j > 0 && MS_COMPARE( ins, arr[j-1] ); j--)
      arr[j] = arr[j-1];
    arr[j] = ins;
  }
}

// quicksort/partition-sort

MS_QUALIFIER
void   MS_SORT          (MS_SORTTYPE *arr, int64_t len, int64_t short_list)

{
  if (0 == short_list)
    short_list = MS_SHORT_THRESH;
  
  if (len <= labs( short_list )) {
    if (short_list > 0)
      MS_SSORT( arr, len );
    return;
  }
  
  int64_t l = 0;
  int64_t r = len - 1;
  int64_t m = len >> 1;
  MS_SORTTYPE pivot;

  {
    // do median of three to find pivot
    MS_SORTTYPE *x = &arr[l];
    MS_SORTTYPE *y = &arr[m];
    MS_SORTTYPE *z = &arr[r];
    
    // bubble sort
    MS_SORTTYPE *swap;
    if (MS_COMPARE( *y, *x ))  { swap = x;  x = y;  y = swap; }
    if (MS_COMPARE( *z, *y ))  { swap = y;  y = z;  z = swap; }
    if (MS_COMPARE( *y, *x ))  { swap = x;  x = y;  y = swap; }
    pivot = *y;
  }

  while (1) {
    while (MS_COMPARE( arr[l], pivot ))  l++;
    while (MS_COMPARE( pivot, arr[r] ))  r--;
    if (l >= r)
      break;  // sublists are partitioned
    {
      MS_SORTTYPE swap = arr[l];  arr[l] = arr[r];  arr[r] = swap;
    }
    l++;
    r--;
  }

  MS_SORT( &arr[0],     l, short_list );
  MS_SORT( &arr[l], len-l, short_list );
}

#else  // ndef MS_SORTKEYTYPE

#ifndef MS_SORTKEY
#define MS_SORTKEY key  // default name of structure sort key
#endif

#ifndef MS_MAXBITS
#define MS_MAXBITS 6L
#endif

// sorts short arrays
// uses insertion sort in this version

MS_QUALIFIER
void   MS_SSORT         (MS_SORTTYPE *arr, int64_t len, uint64_t mask)

{
  if (len <= 1)
    return;

  int64_t i, j;

 for (i = 1; i < len; i++) {
   MS_SORTTYPE ins = arr[i];
   
   for (j = i; (j > 0) && ((arr[j-1].MS_SORTKEY & mask) > (ins.MS_SORTKEY & mask)); j--)
     arr[j] = arr[j-1];
   arr[j] = ins;
 }
}

// sort(s) optimized for large arrays
// stops using this sort once len <= |short_list|
// if short_list > 0, calls the short sort to finish
// else just stops sorting
// if short_list==0 then default value of MS_SHORT_THRESH is used

// radix-exchange sort

MS_QUALIFIER
void   MS_SORT          (MS_SORTTYPE *arr, int64_t len, uint64_t mask, int64_t short_list)

{
  if (len <= 1)
    return;

  if (0 == mask) {
    // compute mask of varying bits from data...
    uint64_t all_zero = _maskr(64);
    uint64_t all_one  = _maskr(64);

    int64_t i;

    for (i = 0; i < len; i++) {
      all_zero &= arr[i].MS_SORTKEY ^ _maskr(64);  // Note: can't just use ~ as type is not known
      all_one  &= arr[i].MS_SORTKEY;
    }
    mask = ~(all_zero | all_one);
    if (mask) {
      // optimize for contiguous fields

      int take = 0;
      for (uint64_t mask1bit = _maskl(1); mask1bit ; mask1bit >>= 1) {
        if (take > 0) {
          mask |= mask1bit;
          take--;
        }
        else if (mask & mask1bit) {
          take = MS_MAXBITS;
          take--;
        }
      }
    }
  }

  if (0 == short_list)
    short_list = MS_SHORT_THRESH;

  if (len <= labs( short_list )) {
    if (short_list > 0)
      MS_SSORT( arr, len, mask );
    return;
  }

  MS_SORTTYPE x, y, *p, *q;
  int64_t  c[1L << MS_MAXBITS];
  int lb;
  unsigned int m;

  // find the interval of bits to sort on
  {
    int i = _leadz( mask );
    if (i == 64) return;
    int j = _leadz( mask ^ (_maskr(64) >> i) ) - i;
    j = (j < MS_MAXBITS) ? j : MS_MAXBITS;  // take min (but don't depend on macro)
    lb = 64 - (i + j);
    m  = (I64(1) << j) - 1;
  }

  // count the pockets
  for (unsigned int j = 0; j <= m; j++)  c[j] = 0;
  p = arr;
  for (int64_t i = 0; i < len; i++) {
    // cast item to 64-bit since shifting/masking requires it
    c[(((uint64_t) (p++)->MS_SORTKEY) >> lb) & m]++;
  }

  {
    unsigned int i, j, k;

    // to save some stack space, make the pointer arrays local 
    MS_SORTTYPE *a[1L << MS_MAXBITS];
    MS_SORTTYPE *b[1L << MS_MAXBITS];
    // convert counts to pointers
    p = arr;
    for (j = 0; j <= m; j++)
      a[j] = p, p += c[j];
    for (j = 0; j < m; j++)
      b[j] = a[j+1];
    b[m] = p;

    // do the fancy exchange algorithm
    for (i = 0; i <= m; i++) {
      while (a[i] < b[i]) {
	q = a[i];
	_prefetch( (uint8_t *)q + 64 );
	x = *q;
        // cast item to 64-bit since shifting/masking requires it
	while ((k = ((uint64_t) x.MS_SORTKEY >> lb) & m) != i) {
	  p = a[k]++;
	  _prefetch( (uint8_t *)p + 64 );
	  y = *p, *p = x, x = y;
	}
	*(a[i]++) = x;
      }
    }
  }

  // sort the pockets recursively
  mask &= ~((uint64_t)m << lb);
  p = arr;
  for (uint64_t j = 0; j <= m; p += c[j], j++) {
    if (mask && (c[j] > 1))
      MS_SORT( p, c[j], mask, short_list );
  }
}

#endif  // End: def / ndef MS_SORTKEYTYPE

#undef MS_SORTTYPE
#undef MS_SORTKEY
#undef MS_QUALIFIER
#undef MS_SHORT_THRESH
#undef MS_MAXBITS
#undef MS_COMPARE
