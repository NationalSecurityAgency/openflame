#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>

// Heap entry may simply be a score
typedef struct score_t
{
  uint32_t score;
} score_t;

#define HEAP_NAME                 minimum
#define minimum_HEAP_ENTRY        score_t
#define minimum_HEAP_INIT         (score_t){.score = UINT32_MAX} 
#define minimum_HEAP_COMPARE(A,B) (A.score > B.score)
#include "flat-heap.h"

// Heap display function
void show_heap(score_t *heap)
{
  int i;
  for(i = 0; i < minimum_heap_size(heap); ++i)
    printf("%08x ", heap[i].score);
  printf("\n");
}

int main(int argc, char* argv[])
{
  // Create a heap with default allocator
  score_t *heap;
  int      N = 10; // heap size
  int      T = 64; // total number of inserts

  if(minimum_heap_create(&heap, N, NULL))
    return 1;
  show_heap(heap);

  // Repeat twice to verify heap reset is working
  for(int k = 0; k < 2; ++k)
  {
    // Check the empty heap returns N for heap_size and 0 on sort
    if(minimum_heap_size(heap) != N)
      return 1;

    if(minimum_heap_sort(heap) != 0)
      return 1;

    // Insert N/2 items
    for(int i = 0; i < N/2; ++i)
      minimum_heap_insert(heap, (score_t){ T-i });
    show_heap(heap);

    // Check sort returns N/2
    if(minimum_heap_sort(heap) != N/2)
      return 1;
    show_heap(heap);

    // Unsort to restore heap property
    minimum_heap_unsort(heap);
    show_heap(heap);

    // Insert N/2 more items to fill heap
    for(int i = N/2; i < N; ++i)
      minimum_heap_insert(heap, (score_t){ T-i });
    show_heap(heap);

    // Check sort returns N
    if(minimum_heap_sort(heap) != N)
      return 1;
    show_heap(heap);

    // Unsort to restore heap property
    minimum_heap_unsort(heap);
    show_heap(heap);

    // Now insert more and check insert returns the worst element in heap
    // After insert, there have been (i+1) total inserts, so worst score is (T+N-i-1)
    for(int i = N; i < T; ++i)
      if((T+N-i-1) != minimum_heap_insert(heap, (score_t){ T-i })->score)
        return 1;
    show_heap(heap);

    // Check sort returns N
    if(minimum_heap_sort(heap) != N)
      return 1;
    show_heap(heap);

    // Unsort to restore heap property
    minimum_heap_unsort(heap);
    show_heap(heap);

    // Check the worst heap entry
    if(minimum_heap_threshold(heap)->score != N)
      return 1;

    // Check reset clears the heap
    if(N != minimum_heap_reset(heap))
      return 1;
    show_heap(heap);
  }

  // Destroy the heap
  minimum_heap_destroy(heap, NULL);

  return 0;
}

/**<stdout
ffffffff ffffffff ffffffff ffffffff ffffffff ffffffff ffffffff ffffffff ffffffff ffffffff 
ffffffff ffffffff ffffffff 00000040 0000003d ffffffff ffffffff 0000003e 0000003f 0000003c 
0000003c 0000003d 0000003e 0000003f 00000040 ffffffff ffffffff ffffffff ffffffff ffffffff 
ffffffff ffffffff ffffffff ffffffff ffffffff 00000040 0000003f 0000003e 0000003d 0000003c 
00000040 0000003e 0000003f 0000003d 0000003c 00000038 00000037 0000003b 00000039 0000003a 
00000037 00000038 00000039 0000003a 0000003b 0000003c 0000003d 0000003e 0000003f 00000040 
00000040 0000003f 0000003e 0000003d 0000003c 0000003b 0000003a 00000039 00000038 00000037 
0000000a 00000009 00000008 00000006 00000007 00000005 00000004 00000003 00000001 00000002 
00000001 00000002 00000003 00000004 00000005 00000006 00000007 00000008 00000009 0000000a 
0000000a 00000009 00000008 00000007 00000006 00000005 00000004 00000003 00000002 00000001 
ffffffff ffffffff ffffffff ffffffff ffffffff ffffffff ffffffff ffffffff ffffffff ffffffff 
ffffffff ffffffff ffffffff 00000040 0000003d ffffffff ffffffff 0000003e 0000003f 0000003c 
0000003c 0000003d 0000003e 0000003f 00000040 ffffffff ffffffff ffffffff ffffffff ffffffff 
ffffffff ffffffff ffffffff ffffffff ffffffff 00000040 0000003f 0000003e 0000003d 0000003c 
00000040 0000003e 0000003f 0000003d 0000003c 00000038 00000037 0000003b 00000039 0000003a 
00000037 00000038 00000039 0000003a 0000003b 0000003c 0000003d 0000003e 0000003f 00000040 
00000040 0000003f 0000003e 0000003d 0000003c 0000003b 0000003a 00000039 00000038 00000037 
0000000a 00000009 00000008 00000006 00000007 00000005 00000004 00000003 00000001 00000002 
00000001 00000002 00000003 00000004 00000005 00000006 00000007 00000008 00000009 0000000a 
0000000a 00000009 00000008 00000007 00000006 00000005 00000004 00000003 00000002 00000001 
ffffffff ffffffff ffffffff ffffffff ffffffff ffffffff ffffffff ffffffff ffffffff ffffffff 
**/

