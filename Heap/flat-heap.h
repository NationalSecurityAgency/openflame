#include <stdlib.h>
#include <string.h>

#if ! defined(HEAP_NAME)
#error heap.h requires '#define HEAP_NAME'
#endif

#define HEAP_MAKE_STR(X)  #X
#define HEAP_CONCAT1(X,Y) HEAP_CONCAT2(X,Y)
#define HEAP_CONCAT2(X,Y) X ## _ ## Y

#define PRIVATE_HEAP_ENTRY_T           HEAP_CONCAT1(HEAP_NAME, HEAP_ENTRY   )
#define PRIVATE_HEAP_INIT_M            HEAP_CONCAT1(HEAP_NAME, HEAP_INIT    )
#define PRIVATE_HEAP_COMPARE_M         HEAP_CONCAT1(HEAP_NAME, HEAP_COMPARE )

#define PRIVATE_HEAP_U                 HEAP_CONCAT1(HEAP_NAME, HEAP_UNION   )

#define PRIVATE_HEAP_HEAPIFY_F         HEAP_CONCAT1(HEAP_NAME, heap_heapify )
#define PRIVATE_HEAP_RESET_F           HEAP_CONCAT1(HEAP_NAME, heap_reset   )

#define PRIVATE_HEAP_CREATE_F          HEAP_CONCAT1(HEAP_NAME, heap_create  ) 
#define PRIVATE_HEAP_DESTROY_F         HEAP_CONCAT1(HEAP_NAME, heap_destroy )
#define PRIVATE_HEAP_SIZE_F            HEAP_CONCAT1(HEAP_NAME, heap_size    )

#define PRIVATE_HEAP_INSERT_F          HEAP_CONCAT1(HEAP_NAME, heap_insert  )
#define PRIVATE_HEAP_SORT_F            HEAP_CONCAT1(HEAP_NAME, heap_sort    )
#define PRIVATE_HEAP_UNSORT_F          HEAP_CONCAT1(HEAP_NAME, heap_unsort  )
#define PRIVATE_HEAP_THRESHOLD_F       HEAP_CONCAT1(HEAP_NAME, heap_threshold)

typedef union PRIVATE_HEAP_U
{
  struct 
  {
    size_t heap_size;
    size_t insert_count;
  };
  PRIVATE_HEAP_ENTRY_T entry;
} PRIVATE_HEAP_U;

inline static void PRIVATE_HEAP_HEAPIFY_F(PRIVATE_HEAP_ENTRY_T *H, size_t i)
{
  PRIVATE_HEAP_U *U = (PRIVATE_HEAP_U *) H;
  size_t heap_size = U[-1].heap_size;

  size_t l, r, c;

  l = (i << 1) + 1;
  r = l + 1;

  if(r < heap_size)
    c = PRIVATE_HEAP_COMPARE_M(H[r], H[l]) ? r : l;  // c is least favorable of r & l
  else if(l < heap_size)
    c = l;
  else
    return;
  
  if(PRIVATE_HEAP_COMPARE_M(H[c], H[i]))
  {
    PRIVATE_HEAP_ENTRY_T T;
  
    T    = H[i];
    H[i] = H[c];
    H[c] = T;
      
    PRIVATE_HEAP_HEAPIFY_F(H, c);
  }
}

inline static size_t PRIVATE_HEAP_RESET_F(PRIVATE_HEAP_ENTRY_T *H)
{
  PRIVATE_HEAP_U *U = (PRIVATE_HEAP_U *) H;
  size_t heap_size = U[-1].heap_size;

  for(size_t i = 0; i < heap_size; ++i)
    H[i] = PRIVATE_HEAP_INIT_M;
  
  U[-1].insert_count = 0;

  return heap_size;
}

inline static int PRIVATE_HEAP_CREATE_F(PRIVATE_HEAP_ENTRY_T **H, size_t heap_size, void* (*allocator)(size_t bytes))
{
  if(allocator == NULL)
    allocator = &malloc;

  PRIVATE_HEAP_U *U = (PRIVATE_HEAP_U *) allocator(sizeof(PRIVATE_HEAP_U) + heap_size*sizeof(PRIVATE_HEAP_ENTRY_T));

  if(U == NULL)
    return 1;

  U[0].heap_size = heap_size;
  *H = (PRIVATE_HEAP_ENTRY_T *) &U[1].entry;

  PRIVATE_HEAP_RESET_F(*H);
  
  return 0;
}

inline static void PRIVATE_HEAP_DESTROY_F(PRIVATE_HEAP_ENTRY_T *H, void (*deallocator)(void *pointer))
{
  PRIVATE_HEAP_U *U = (PRIVATE_HEAP_U *) H;

  if(deallocator == NULL)
    deallocator = &free;

  deallocator(&U[-1]);
}

inline static size_t PRIVATE_HEAP_SIZE_F(PRIVATE_HEAP_ENTRY_T *H)
{
  PRIVATE_HEAP_U *U = (PRIVATE_HEAP_U *) H;
  return U[-1].heap_size;
}

inline static PRIVATE_HEAP_ENTRY_T* PRIVATE_HEAP_INSERT_F(PRIVATE_HEAP_ENTRY_T *H, PRIVATE_HEAP_ENTRY_T entry)
{
  PRIVATE_HEAP_U *U = (PRIVATE_HEAP_U *) H;

  if(PRIVATE_HEAP_COMPARE_M(H[0], entry))
  { 
    H[0] = entry;
    PRIVATE_HEAP_HEAPIFY_F(H, 0);
    U[-1].insert_count += 1;
  }

  return &H[0];
}

inline static size_t PRIVATE_HEAP_SORT_F(PRIVATE_HEAP_ENTRY_T *H)
{
  PRIVATE_HEAP_U *U = (PRIVATE_HEAP_U *) H;
  size_t heap_size = U[-1].heap_size;
  PRIVATE_HEAP_ENTRY_T T;

  for(size_t i = heap_size - 1; i > 0; --i) 
  {
    T    = H[i];
    H[i] = H[0];
    H[0] = T;

    U[-1].heap_size -= 1;
  
    PRIVATE_HEAP_HEAPIFY_F(H, 0);
  }
 
  U[-1].heap_size = heap_size;

  size_t insert_count = U[-1].insert_count;
  return (insert_count < heap_size) ? insert_count : heap_size;
}

inline static void PRIVATE_HEAP_UNSORT_F(PRIVATE_HEAP_ENTRY_T *H)
{
  PRIVATE_HEAP_U *U = (PRIVATE_HEAP_U *) H;
  size_t heap_size = U[-1].heap_size;
  size_t i, j;
  PRIVATE_HEAP_ENTRY_T T;
  
  for(i = 0, j = heap_size - 1; i < j; ++i, --j)
    {
      T    = H[i];
      H[i] = H[j];
      H[j] = T;
    }
}

inline static PRIVATE_HEAP_ENTRY_T* PRIVATE_HEAP_THRESHOLD_F(PRIVATE_HEAP_ENTRY_T *H)
{
  return &H[0];
}

#undef HEAP_NAME

