#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>

// Heap entry consists of score and character tag
typedef struct entry_t
{
  int  score;
  char tag;
} entry_t;

// Defines for a max heap
#define HEAP_NAME                sample
#define sample_HEAP_ENTRY        entry_t
#define sample_HEAP_INIT         (entry_t){.score = -1, .tag = 1} 
#define sample_HEAP_COMPARE(A,B) (A.score < B.score)
#include "flat-heap.h"

// Heap display function
void show_heap(entry_t *heap)
{
  int i;
  for(i = 0; i < sample_heap_size(heap); ++i)
    printf("(%d,%c)", heap[i].score, heap[i].tag >= 0x20 ? heap[i].tag : '.');
  printf("\n");
}

int main(int argc, char* argv[])
{
  // Create a heap with default allocator
  entry_t *heap;
  int      N = 10; // heap size
  int      T = 64; // total number of inserts

  if(sample_heap_create(&heap, N, NULL))
    return 1;
  show_heap(heap);

  // Repeat twice to verify heap reset is working
  for(int k = 0; k < 2; ++k)
  {
    // Check the empty heap returns N for heap_size and 0 on sort
    if(sample_heap_size(heap) != N)
      return 1;

    if(sample_heap_sort(heap) != 0)
      return 1;

    // Insert N/2 items
    for(int i = 0; i < N/2; ++i)
      sample_heap_insert(heap, (entry_t){ i, i });
    show_heap(heap);

    // Check sort returns N/2
    if(sample_heap_sort(heap) != N/2)
      return 1;
    show_heap(heap);

    // Unsort to restore heap property
    sample_heap_unsort(heap);
    show_heap(heap);

    // Insert N/2 more items to fill heap
    for(int i = N/2; i < N; ++i)
      sample_heap_insert(heap, (entry_t){ i, i });
    show_heap(heap);

    // Check sort returns N
    if(sample_heap_sort(heap) != N)
      return 1;
    show_heap(heap);

    // Unsort to restore heap property
    sample_heap_unsort(heap);
    show_heap(heap);

    // Now insert more and check insert returns the worst element in heap
    // After insert, there have been (i+1) total inserts, so worst score is (i+1-N)
    for(int i = N; i < T; ++i)
      if((i+1-N) != sample_heap_insert(heap, (entry_t){ i, i })->score)
        return 1;
    show_heap(heap);

    // Check sort returns N
    if(sample_heap_sort(heap) != N)
      return 1;
    show_heap(heap);

    // Unsort to restore heap property
    sample_heap_unsort(heap);
    show_heap(heap);

    // Check the worst heap entry
    if(sample_heap_threshold(heap)->score != (T - N))
      return 1;

    // Check reset clears the heap
    if(N != sample_heap_reset(heap))
      return 1;
    show_heap(heap);
  }

  // Destroy the heap
  sample_heap_destroy(heap, NULL);

  return 0;
}

/**<stdout
(-1,.)(-1,.)(-1,.)(-1,.)(-1,.)(-1,.)(-1,.)(-1,.)(-1,.)(-1,.)
(-1,.)(-1,.)(-1,.)(0,.)(3,.)(-1,.)(-1,.)(2,.)(1,.)(4,.)
(4,.)(3,.)(2,.)(1,.)(0,.)(-1,.)(-1,.)(-1,.)(-1,.)(-1,.)
(-1,.)(-1,.)(-1,.)(-1,.)(-1,.)(0,.)(1,.)(2,.)(3,.)(4,.)
(0,.)(2,.)(1,.)(3,.)(4,.)(8,.)(9,.)(5,.)(7,.)(6,.)
(9,.)(8,.)(7,.)(6,.)(5,.)(4,.)(3,.)(2,.)(1,.)(0,.)
(0,.)(1,.)(2,.)(3,.)(4,.)(5,.)(6,.)(7,.)(8,.)(9,.)
(54,6)(55,7)(56,8)(58,:)(57,9)(59,;)(60,<)(61,=)(63,?)(62,>)
(63,?)(62,>)(61,=)(60,<)(59,;)(58,:)(57,9)(56,8)(55,7)(54,6)
(54,6)(55,7)(56,8)(57,9)(58,:)(59,;)(60,<)(61,=)(62,>)(63,?)
(-1,.)(-1,.)(-1,.)(-1,.)(-1,.)(-1,.)(-1,.)(-1,.)(-1,.)(-1,.)
(-1,.)(-1,.)(-1,.)(0,.)(3,.)(-1,.)(-1,.)(2,.)(1,.)(4,.)
(4,.)(3,.)(2,.)(1,.)(0,.)(-1,.)(-1,.)(-1,.)(-1,.)(-1,.)
(-1,.)(-1,.)(-1,.)(-1,.)(-1,.)(0,.)(1,.)(2,.)(3,.)(4,.)
(0,.)(2,.)(1,.)(3,.)(4,.)(8,.)(9,.)(5,.)(7,.)(6,.)
(9,.)(8,.)(7,.)(6,.)(5,.)(4,.)(3,.)(2,.)(1,.)(0,.)
(0,.)(1,.)(2,.)(3,.)(4,.)(5,.)(6,.)(7,.)(8,.)(9,.)
(54,6)(55,7)(56,8)(58,:)(57,9)(59,;)(60,<)(61,=)(63,?)(62,>)
(63,?)(62,>)(61,=)(60,<)(59,;)(58,:)(57,9)(56,8)(55,7)(54,6)
(54,6)(55,7)(56,8)(57,9)(58,:)(59,;)(60,<)(61,=)(62,>)(63,?)
(-1,.)(-1,.)(-1,.)(-1,.)(-1,.)(-1,.)(-1,.)(-1,.)(-1,.)(-1,.)
**/

