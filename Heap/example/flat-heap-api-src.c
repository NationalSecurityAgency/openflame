typedef struct entry_t
{
  int  score;
  char tag[16];
} entry_t;

#define HEAP_NAME                 example
#define example_HEAP_ENTRY        entry_t
#define example_HEAP_INIT         (entry_t){0} 
#define example_HEAP_COMPARE(A,B) (A.score < B.score)
#include "flat-heap.h"

