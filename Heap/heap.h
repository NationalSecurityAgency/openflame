#include <stdlib.h>
#include <stdbool.h>
#include <stdint.h>

#if ! defined(HEAP_NAME)
#error heap.h requires '#define HEAP_NAME'
#endif

#define HEAP_MAKE_STR(X)  #X
#define HEAP_CONCAT1(X,Y) HEAP_CONCAT2(X,Y)
#define HEAP_CONCAT2(X,Y) X ## _ ## Y

#define PRIVATE_HEAP_INDEX             HEAP_CONCAT1(HEAP_NAME, HEAP_INDEX)
#define PRIVATE_HEAP_SCORE             HEAP_CONCAT1(HEAP_NAME, HEAP_SCORE)
#define PRIVATE_HEAP_INIT              HEAP_CONCAT1(HEAP_NAME, HEAP_INIT)

#if defined(HEAP_SORT_ON_INDEX)
#define PRIVATE_HEAP_COMPARE_SCORE     HEAP_CONCAT1(HEAP_NAME, HEAP_COMPARE_SCORE)
#define PRIVATE_HEAP_COMPARE_INDEX     HEAP_CONCAT1(HEAP_NAME, HEAP_COMPARE_INDEX)
#else
#define PRIVATE_HEAP_COMPARE           HEAP_CONCAT1(HEAP_NAME, HEAP_COMPARE)
#endif

#define PRIVATE_HEAP_NODE_T            HEAP_CONCAT1(HEAP_NAME, heap_node_t)
#define PRIVATE_HEAP_T                 HEAP_CONCAT1(HEAP_NAME, heap_t)

#define PRIVATE_HEAP_INIT_F            HEAP_CONCAT1(HEAP_NAME, heap_init)
#define PRIVATE_HEAP_INIT_PNTR_F       HEAP_CONCAT1(HEAP_NAME, heap_init_pointer)
#define PRIVATE_HEAP_INIT_SAFE_F       HEAP_CONCAT1(HEAP_NAME, heap_init_safe)

#define PRIVATE_HEAP_RESET_F           HEAP_CONCAT1(HEAP_NAME, heap_reset)
#define PRIVATE_HEAP_FREE_F            HEAP_CONCAT1(HEAP_NAME, heap_free)
#define PRIVATE_HEAP_COMPARATOR        HEAP_CONCAT1(HEAP_NAME, heap_comparator)  
#define PRIVATE_HEAP_HEAPIFY_F         HEAP_CONCAT1(HEAP_NAME, heap_heapify)
#define PRIVATE_HEAP_INSERT_F          HEAP_CONCAT1(HEAP_NAME, heap_insert)
#define PRIVATE_HEAP_THRESHOLD_F       HEAP_CONCAT1(HEAP_NAME, heap_threshold)
#define PRIVATE_HEAP_SORT_F            HEAP_CONCAT1(HEAP_NAME, heap_sort)
#define PRIVATE_HEAP_UNSORT_F          HEAP_CONCAT1(HEAP_NAME, heap_unsort)

#define HEAP_FREE_OBJECT 0x01
#define HEAP_FREE_HEAP   0x02

typedef struct PRIVATE_HEAP_NODE_T
{
  PRIVATE_HEAP_INDEX index;
  PRIVATE_HEAP_SCORE score;
} PRIVATE_HEAP_NODE_T;

typedef struct PRIVATE_HEAP_T
{
  uint64_t       n;
  PRIVATE_HEAP_NODE_T *heap;

  uint64_t       flag;
} PRIVATE_HEAP_T;

inline static PRIVATE_HEAP_T * PRIVATE_HEAP_INIT_F(uint64_t size)
{
  PRIVATE_HEAP_T *H;
  uint64_t  i;

  H = (PRIVATE_HEAP_T *) calloc(1, sizeof(PRIVATE_HEAP_T));

  if(H == NULL)
    return NULL;

  H->n    = size;
  H->heap = (PRIVATE_HEAP_NODE_T *) calloc(H->n, sizeof(PRIVATE_HEAP_NODE_T));

  if(H->heap == NULL)
  {
    free(H);
    return NULL;
  }

  for(i = 0; i < H->n; ++i)
    H->heap[i].score = PRIVATE_HEAP_INIT;

  H->flag = HEAP_FREE_OBJECT | HEAP_FREE_HEAP;

  return H;
}

inline static PRIVATE_HEAP_T * PRIVATE_HEAP_INIT_PNTR_F(uint64_t size, void *buffer, bool init)
{
  PRIVATE_HEAP_T *H;
  uint64_t  i;

  H = (PRIVATE_HEAP_T *) calloc(1, sizeof(PRIVATE_HEAP_T));

  if(H == NULL)
    return NULL;

  H->n    = size;
  H->heap = (PRIVATE_HEAP_NODE_T *) buffer;

  if(H->heap == NULL)
  {
    free(H);
    return NULL;
  }

  if(init)
    for(i = 0; i < H->n; ++i)
      H->heap[i].score = PRIVATE_HEAP_INIT;

  H->flag = HEAP_FREE_OBJECT;

  return H;
}

inline static size_t PRIVATE_HEAP_INIT_SAFE_F(PRIVATE_HEAP_T *H, uint64_t size, void *buffer, bool init)
{
  if(buffer == NULL)  // return number of bytes needed
    return size * sizeof(PRIVATE_HEAP_NODE_T);

  uint64_t  i;

  H->n    = size;
  H->heap = (PRIVATE_HEAP_NODE_T *) buffer;

  if(init)
    for(i = 0; i < H->n; ++i)
      H->heap[i].score = PRIVATE_HEAP_INIT;

  H->flag = 0;

  return 0;
}

inline static void PRIVATE_HEAP_RESET_F(PRIVATE_HEAP_T *H)
{
  uint64_t i;

  for(i = 0; i < H->n; ++i)
    H->heap[i].score = PRIVATE_HEAP_INIT;
}

inline static void PRIVATE_HEAP_FREE_F(PRIVATE_HEAP_T *H)
{
  if(H)
  {
    if(H->flag & HEAP_FREE_HEAP)
      free(H->heap);
    if(H->flag & HEAP_FREE_OBJECT)
      free(H);
  }
}

// return 0 if (i0,s0) is more favorable
// return 1 if (i1,s1) is more favorable
//
// HEAP_COMPARE_SCORE
// >0 -- s1 is more favorable
//  0 -- tie
// <0 -- s0 is more favorable
inline static int PRIVATE_HEAP_COMPARATOR(PRIVATE_HEAP_INDEX i0, PRIVATE_HEAP_SCORE s0, PRIVATE_HEAP_INDEX i1, PRIVATE_HEAP_SCORE s1)
{
#if defined(HEAP_SORT_ON_INDEX)
  if(PRIVATE_HEAP_COMPARE_SCORE(s0, s1) != 0)
    return PRIVATE_HEAP_COMPARE_SCORE(s0, s1) > 0 ? 1 : 0;
  else
    return PRIVATE_HEAP_COMPARE_INDEX(i0, i1) > 0 ? 1 : 0;
#else
  (void) i0;
  (void) i1;
  return PRIVATE_HEAP_COMPARE(s0, s1);
#endif
}

inline static void PRIVATE_HEAP_HEAPIFY_F(PRIVATE_HEAP_T *H, uint64_t i)
{
  uint64_t l, r, c;

  l = (i << 1) + 1;
  r = l + 1;

  if(r < H->n)
    c = PRIVATE_HEAP_COMPARATOR(H->heap[r].index, H->heap[r].score, H->heap[l].index, H->heap[l].score) ? r : l;
  else if(l < H->n)
    c = l;
  else
    return;

  if(PRIVATE_HEAP_COMPARATOR(H->heap[c].index, H->heap[c].score, H->heap[i].index, H->heap[i].score))
  {
    PRIVATE_HEAP_NODE_T T;

    T           = H->heap[ i];
    H->heap[ i] = H->heap[ c];
    H->heap[ c] = T;

    PRIVATE_HEAP_HEAPIFY_F(H, c);
  }
}

inline static PRIVATE_HEAP_SCORE PRIVATE_HEAP_THRESHOLD_F(PRIVATE_HEAP_T *H)
{
  return H->heap[0].score;
}

inline static PRIVATE_HEAP_SCORE PRIVATE_HEAP_INSERT_F(PRIVATE_HEAP_T *H, PRIVATE_HEAP_INDEX index, PRIVATE_HEAP_SCORE score)
{
  if(PRIVATE_HEAP_COMPARATOR(H->heap[0].index, H->heap[0].score, index, score))
  {      
    H->heap[0].score = score;
    H->heap[0].index = index;

    PRIVATE_HEAP_HEAPIFY_F(H, 0);
  }

  return H->heap[0].score;
}

inline static uint64_t PRIVATE_HEAP_SORT_F(PRIVATE_HEAP_T *H)
{
  uint64_t i, N;
  PRIVATE_HEAP_NODE_T T;

  N = H->n;

  for(i = H->n - 1; i > 0; --i)
  {
    T           = H->heap[ i];
    H->heap[ i] = H->heap[ 0];
    H->heap[ 0] = T;

    H->n--;

    PRIVATE_HEAP_HEAPIFY_F(H, 0);
  }

  H->n = N;

  uint64_t l = 0;
  uint64_t r = N;

  while(l < r)
  {
    uint64_t m = (l + r) >> 1;

    if(H->heap[ m].score == PRIVATE_HEAP_INIT)
      r = m;
    else
      l = m + 1;
  }

  return r;
}

inline static void PRIVATE_HEAP_UNSORT_F(PRIVATE_HEAP_T *H)
{
  uint64_t      i, j;
  PRIVATE_HEAP_NODE_T T;

  for(i = 0, j = H->n - 1; i < j; ++i, --j)
  {
    T           = H->heap[ i];
    H->heap[ i] = H->heap[ j];
    H->heap[ j] = T;
  }
}

#undef HEAP_FREE_OBJECT
#undef HEAP_FREE_HEAP
#undef HEAP_SORT_ON_INDEX
#undef HEAP_NAME

