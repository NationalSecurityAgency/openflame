/** \file
 * flat-heap-api.c is example code generated from flat-heap.h.
 * Functions are documented to describe the flat-heap API.
 * The prefix 'example' is the HEAP_NAME.
 **/

typedef struct entry_t
{
  int  score;
  char tag[16];
} entry_t;

//! [union]
typedef union example_HEAP_UNION
{
  struct
  {
    size_t heap_size;
    size_t insert_count;
  };
  entry_t entry;
} example_HEAP_UNION;
//! [union]

/**
 * \brief Restores the heap propery for entry i and its children.
 *
 * \param[in,out] H  heap object
 * \param[in]     i  integer index of entry
 **/

inline static void example_heap_heapify(entry_t *H, size_t i)
{
  example_HEAP_UNION *U = (example_HEAP_UNION *) H;
  size_t heap_size = U[-1].heap_size;

  size_t l, r, c;

  l = (i << 1) + 1;
  r = l + 1;

  if(r < heap_size)
    c = (H[r].score < H[l].score) ? r : l;
  else if(l < heap_size)
    c = l;
  else
    return;

  if((H[c].score < H[i].score))
  {
    entry_t T;

    T = H[i];
    H[i] = H[c];
    H[c] = T;

    example_heap_heapify(H, c);
  }
}

/**
 * \brief Resets all heap entries to example_HEAP_INIT.
 *
 * \param[in,out] H  heap object
 * \return           heap size
 **/

inline static size_t example_heap_reset(entry_t *H)
{
  example_HEAP_UNION *U = (example_HEAP_UNION *) H;
  size_t heap_size = U[-1].heap_size;

  for(size_t i = 0; i < heap_size; ++i)
    H[i] = (entry_t){0};

  U[-1].insert_count = 0;

  return heap_size;
}

/**
 * \brief Create a new heap of N entries.
 *
 * \param[out]  H          heap object
 * \param[in]   heap_size  number of heap entries
 * \param[in]   allocator  (optional) function pointer to memory allocator -or- NULL
 * \return                 0 on success
 *
 * \note malloc is used if allocator is NULL.
 **/

//! [allocate]
inline static int example_heap_create(entry_t **H, size_t heap_size, void* (*allocator)(size_t bytes))
{
  if(allocator == ((void *)0))
    allocator = &malloc;

  example_HEAP_UNION *U = allocator(sizeof(example_HEAP_UNION) + heap_size*sizeof(entry_t));

  if(U == ((void *)0))
    return 1;

  U[0].heap_size = heap_size;
  *H = (entry_t *) &U[1].entry;

  example_heap_reset(*H);

  return 0;
}
//! [allocate]

/**
 * \brief Destroy a heap, freeing all associated memory
 *
 * \param[in]  H           heap object
 * \param[in]  deallocator (optional) function pointer to memory deallocator -or- NULL
 *
 * \note free is used if deallocator is NULL.
 **/

inline static void example_heap_destroy(entry_t *H, void (*deallocator)(void *pointer))
{
  example_HEAP_UNION *U = (example_HEAP_UNION *) H;

  if(deallocator == ((void *)0))
    deallocator = &free;

  deallocator(&U[-1]);
}

/**
 * \brief Return heap size.
 *
 * \param[in]  H  heap object
 * \return        heap size
 **/

//! [size]
inline static size_t example_heap_size(entry_t *H)
{
  example_HEAP_UNION *U = (example_HEAP_UNION *) H;
  return U[-1].heap_size;
}
//! [size]

/**
 * \brief Attempt to insert an entry into heap, return pointer to worst heap entry.
 *
 * \param[in,out] H      heap object
 * \param[in]     entry  new entry for heap
 * \return               pointer to worst heap entry
 **/

inline static entry_t* example_heap_insert(entry_t *H, entry_t entry)
{
  example_HEAP_UNION *U = (example_HEAP_UNION *) H;

  if((H[0].score < entry.score))
  {
    H[0] = entry;
    example_heap_heapify(H, 0);
    U[-1].insert_count += 1;
  }

  return &H[0];
}

/**
 * \brief Perform an inplace heap sort 
 *
 * \param[in,out] H  heap object
 *
 * \warning MUST call example_heap_unsort() before using the heap
 * object again (except to destroy the heap).
 *
 * \return Minimum of the heap size and the number of successful heap inserts.
 **/

inline static size_t example_heap_sort(entry_t *H)
{
  example_HEAP_UNION *U = (example_HEAP_UNION *) H;
  size_t heap_size = U[-1].heap_size;
  entry_t T;

  for(size_t i = heap_size - 1; i > 0; --i)
  {
    T = H[i];
    H[i] = H[0];
    H[0] = T;

    U[-1].heap_size -= 1;

    example_heap_heapify(H, 0);
  }

  U[-1].heap_size = heap_size;

  return U[-1].insert_count < U[-1].heap_size ? U[-1].insert_count : U[-1].heap_size;
}

/**
 * \brief Restore the heap property after a call to example_heap_sort()
 *
 * \param[in,out] H   heap object
 **/

inline static void example_heap_unsort(entry_t *H)
{
  example_HEAP_UNION *U = (example_HEAP_UNION *) H;
  size_t heap_size = U[-1].heap_size;
  size_t i, j;
  entry_t T;

  for(i = 0, j = heap_size - 1; i < j; ++i, --j)
    {
      T = H[i];
      H[i] = H[j];
      H[j] = T;
    }
}

/**
 * \brief Return pointer to worst heap entry.
 * 
 * \param[in] H   heap object
 * \return        pointer to worst heap entry
 **/

inline static entry_t* example_heap_threshold(entry_t *H)
{
  return &H[0];
}

