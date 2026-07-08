#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>

// Heap entry consists of rank used for ordering and a tracking id 
typedef struct rank_id_t
{
  int64_t   rank;
  uint64_t  id;
} rank_id_t;

// Hacker's Delight Helper for integer absolute value
#define ABS(x) (((x >> 62) | 1) * x)

// Defines for a max heap
#define HEAP_NAME             abs
#define abs_HEAP_ENTRY        rank_id_t
#define abs_HEAP_INIT         (rank_id_t){.rank = 0, .id = 0} 
#define abs_HEAP_COMPARE(A,B) (ABS(A.rank) < ABS(B.rank))
#include "flat-heap.h"

// Heap display function
void show_heap(rank_id_t *heap)
{
  int i;
  for(i = 0; i < abs_heap_size(heap); ++i)
    printf("(%ld,%ld)", heap[i].rank, heap[i].id);
  printf("\n");
}

int main(int argc, char* argv[])
{
  // Create a heap with default allocator
  rank_id_t *heap;
  int        N = 10; // heap size
  int        T = 64; // total number of inserts

  if(abs_heap_create(&heap, N, NULL))
    return 1;
  show_heap(heap);

  // Repeat twice to verify heap reset is working
  for(int k = 0; k < 2; ++k)
  {
    // Check the empty heap returns N for heap_size and 0 on sort
    if(abs_heap_size(heap) != N)
      return 1;

    if(abs_heap_sort(heap) != 0)
      return 1;

    // Insert N/2 items
    for(int64_t i = 1; i <= N/2; ++i)
      abs_heap_insert(heap, (rank_id_t){ .rank = (i * (1 - 2*(i&1))), .id = i });
    show_heap(heap);

    // Check sort returns N/2
    if(abs_heap_sort(heap) != N/2)
      return 1;
    show_heap(heap);

    // Unsort to restore heap property
    abs_heap_unsort(heap);
    show_heap(heap);

    // Insert N/2 more items to fill heap
    for(int64_t i = N/2 + 1; i <= N; ++i)
      abs_heap_insert(heap, (rank_id_t){ .rank = (i * (1 - 2*(i&1))), .id = i });
    show_heap(heap);

    // Check sort returns N
    if(abs_heap_sort(heap) != N)
      return 1;
    show_heap(heap);

    // Unsort to restore heap property
    abs_heap_unsort(heap);
    show_heap(heap);

    // Now insert more and check insert returns the worst element in heap
    // After insert, there have been (i+1) total inserts, so worst score is +/-(i+1-N)
    for(int64_t i = N + 1, j = 2; i <= T; ++i, ++j)
      if((j * (1 - 2*(j&1))) != abs_heap_insert(heap, (rank_id_t){ .rank = (i * (1 - 2*(i&1))), .id = i })->rank)
        return 1;
    show_heap(heap);

    // Check sort returns N
    if(abs_heap_sort(heap) != N)
      return 1;
    show_heap(heap);

    // Unsort to restore heap property
    abs_heap_unsort(heap);
    show_heap(heap);

    // Check the worst heap entry
    int64_t j = T - N + 1;
    if(abs_heap_threshold(heap)->rank != (j * (1 - 2*(j&1))))
      return 1;

    // Check reset clears the heap
    if(N != abs_heap_reset(heap))
      return 1;
    show_heap(heap);
  }

  // Destroy the heap
  abs_heap_destroy(heap, NULL);

  return 0;
}

/**<stdout
(0,0)(0,0)(0,0)(0,0)(0,0)(0,0)(0,0)(0,0)(0,0)(0,0)
(0,0)(0,0)(0,0)(-1,1)(4,4)(0,0)(0,0)(-3,3)(2,2)(-5,5)
(-5,5)(4,4)(-3,3)(2,2)(-1,1)(0,0)(0,0)(0,0)(0,0)(0,0)
(0,0)(0,0)(0,0)(0,0)(0,0)(-1,1)(2,2)(-3,3)(4,4)(-5,5)
(-1,1)(-3,3)(2,2)(4,4)(-5,5)(-9,9)(10,10)(6,6)(8,8)(-7,7)
(10,10)(-9,9)(8,8)(-7,7)(6,6)(-5,5)(4,4)(-3,3)(2,2)(-1,1)
(-1,1)(2,2)(-3,3)(4,4)(-5,5)(6,6)(-7,7)(8,8)(-9,9)(10,10)
(-55,55)(56,56)(-57,57)(-59,59)(58,58)(60,60)(-61,61)(62,62)(64,64)(-63,63)
(64,64)(-63,63)(62,62)(-61,61)(60,60)(-59,59)(58,58)(-57,57)(56,56)(-55,55)
(-55,55)(56,56)(-57,57)(58,58)(-59,59)(60,60)(-61,61)(62,62)(-63,63)(64,64)
(0,0)(0,0)(0,0)(0,0)(0,0)(0,0)(0,0)(0,0)(0,0)(0,0)
(0,0)(0,0)(0,0)(-1,1)(4,4)(0,0)(0,0)(-3,3)(2,2)(-5,5)
(-5,5)(4,4)(-3,3)(2,2)(-1,1)(0,0)(0,0)(0,0)(0,0)(0,0)
(0,0)(0,0)(0,0)(0,0)(0,0)(-1,1)(2,2)(-3,3)(4,4)(-5,5)
(-1,1)(-3,3)(2,2)(4,4)(-5,5)(-9,9)(10,10)(6,6)(8,8)(-7,7)
(10,10)(-9,9)(8,8)(-7,7)(6,6)(-5,5)(4,4)(-3,3)(2,2)(-1,1)
(-1,1)(2,2)(-3,3)(4,4)(-5,5)(6,6)(-7,7)(8,8)(-9,9)(10,10)
(-55,55)(56,56)(-57,57)(-59,59)(58,58)(60,60)(-61,61)(62,62)(64,64)(-63,63)
(64,64)(-63,63)(62,62)(-61,61)(60,60)(-59,59)(58,58)(-57,57)(56,56)(-55,55)
(-55,55)(56,56)(-57,57)(58,58)(-59,59)(60,60)(-61,61)(62,62)(-63,63)(64,64)
(0,0)(0,0)(0,0)(0,0)(0,0)(0,0)(0,0)(0,0)(0,0)(0,0)
**/

