// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: This file "pdeal.c" contains parallel algorithms for
// counting and partitioning on bit fields, both in-place and
// out-of-place.

#include <assert.h>
#include <pthread.h>
#include "private.h"
#include "partition.h"
#include "memperm.h"


/*** COUNTING IN PARALLEL ***/

PRIVATE void
Count_Parallel(const usort_plan_t* plan, int64_t n, void* source,
               const uint64_t* splitters, uint64_t* counts, void* shared)
{
  const usort_task_t* task = plan->task;
  const size_t s_item = task->s_item;
  const int64_t n_threads = loom_warp_size();
  const int64_t i_thread  = loom_thread_id();
  const int64_t power = splitters
    ? ((split_parms_t*)(plan->parameters))->split.power
    : ((precount_parms_t*)(plan->parameters))->field.span;
  const int64_t radix = INT64_C(1) << power;
  const int64_t wpl = usort_words_per_line();

  // Allocate a local array of counts on the stack and align it
  uint64_t rawcounts[radix + wpl - 1];
  uint64_t* mycounts = usort_align64(rawcounts, wpl);

  // STEP 1: The threads divide up the items evenly and count them.
  int64_t i_myitems = (n * i_thread) / n_threads;
  void*   p_myitems = (char*)source + s_item * i_myitems;
  int64_t n_myitems = (n * (i_thread + 1)) / n_threads - i_myitems;
  if (splitters == NULL) {
    precount_parms_t* parms = plan->parameters;
    parms->counter(n_myitems, p_myitems, parms->field, mycounts, s_item);
  }
  else {
    split_parms_t* parms = plan->parameters;
    parms->counter(n_myitems, p_myitems, parms->split, splitters, mycounts, s_item);
  }

  // STEP 2: Share the pointers to the local arrays
  uint64_t (*pointers)[wpl] = (uint64_t (*)[wpl]) shared;
  pointers[i_thread][0] = (uint64_t) &mycounts[0];
  Loom_Barrier();
  uint64_t* slices[n_threads];
  for (int64_t i = 0; i < n_threads; i++)
    slices[i] = (uint64_t*) pointers[i][0];

  // STEP 3: Sum up counts across threads.  Thread i computes count j if
  // (j >> line) % n_threads == i, where line = log2(words per line).
  int64_t line = _trailz(wpl);
  line = MIN(line, power);
  int64_t i, j, k;
  // OPTME: could use some #cases action on 'line'
  for (i = i_thread; (i << line) < radix; i += n_threads) {
    for (j = 0; j < INT64_C(1) << line; j++)
      counts[(i << line) + j] = 0;
    for (k = 0; k < n_threads; k++)
      for (j = 0; j < INT64_C(1) << line; j++)
        counts[(i << line) + j] += slices[k][(i << line) + j];
  }

  // Don't deallocate the local counts until everyone is done
  Loom_Barrier();
}


/*** IN-PLACE PARTITIONING IN PARALLEL ***/

// The array counts[0:radix-1][0:radix-1] of nonnegative integers
// represents a flow on the complete directed graph on 'radix' nodes.
// (For each node i, the sum of the incoming values counts[*][i] equals
// the sum of the outgoing values counts[i][*].)  The function
// find_cycle() helps decompose the flow into simple cycles.
// Specifically, it finds a directed cycle such that the minimum flow
// value f along this cycle is positive, and it deducts f from each
// directed arc along the cycle.  Each call to find_cycle() thus
// increases the number of arcs with zero flow.  At the same time, the
// function copies the pointers chunks[i][j], for each arc i->j along
// the cycle, into the array cycle[], and it then increments
// chunks[i][j] by f * s_item.  It stores f in *p_move and returns the
// cycle length.  It ignores self-loops (arcs of the form i->i).
//
// The search begins at node i_start, but the returned cycle need not
// pass through that node.  If the flow out of node i_start is zero,
// then find_cycle() returns 0.

static int64_t
find_cycle(int64_t d_counts, int64_t radix, int64_t i_start, size_t s_item,
           uint64_t counts[radix][d_counts], char* chunks[radix][d_counts],
           char* cycle[], int64_t* p_move)
{
  int64_t i, j, k, l_cycle, cycle_start;
  int64_t m = radix-1;
  int64_t nodes[radix];

  // Find an initial arc
  i = i_start;
  for (j = i+1 & m; j != i && counts[i][j] == 0; j = j+1 & m)
    ;
  if (j == i)
    return 0;
  nodes[0] = i;
  nodes[1] = j;
  l_cycle = 2;

  do {
    i = j;
    // Seek an arc that forms a cycle
    for (cycle_start = l_cycle-3; cycle_start >= 0; cycle_start--) {
      j = nodes[cycle_start];
      if (counts[i][j] > 0)
        break;
    }
    if (cycle_start < 0) {
      // Find any other arc out of node i
      for (j = i+1 & m; counts[i][j] == 0; j = j+1 & m)
        ;
      nodes[l_cycle++] = j;
    }
  } while (cycle_start < 0);

  // Find the number of items to move. Here i == nodes[l_cycle-1],
  // j == nodes[cycle_start], and i->j is the cycle-closing arc.
  int64_t min_count = counts[i][j];
  l_cycle -= cycle_start;
  for (k = 1; k < l_cycle; k++) {
    i = j;
    j = nodes[cycle_start+k];
    min_count = MIN(min_count, counts[i][j]);
  }
  // Update the counts and pointers
  j = nodes[cycle_start];
  for (k = l_cycle-1; k >= 0; k--) {
    i = nodes[cycle_start+k];
    cycle[k] = chunks[i][j];
    chunks[i][j] += min_count * s_item;
    counts[i][j] -= min_count;
    j = i;
  }
  *p_move = min_count;
  return l_cycle;
}

PRIVATE void
Sessile_Partition(const usort_plan_t* plan, const uint64_t lengths[],
                  const uint64_t splitters[], void* source, void* shared)
{
  const usort_task_t* task = plan->task;
  const int64_t power = splitters
    ? ((split_parms_t*)(plan->parameters))->split.power
    : ((sessile_parms_t*)(plan->parameters))->field.span;
  const size_t s_item = task->s_item;
  const int32_t i_thread = loom_thread_id();
  const int32_t n_threads = loom_warp_size();
  const int64_t i_virtual = (i_thread << power) / n_threads;
  const int64_t n_virtual = (i_thread+1 << power) / n_threads - i_virtual;
  const int64_t radix = INT64_C(1) << power;
  const int64_t flip = (task->flags & USORT_REVERSE) ? radix-1 : INT64_C(0);
  const int64_t wpl = usort_words_per_line();
  const int64_t d_counts = MAX(radix, wpl);

  // Regard the shared space as a matrix of counts and a matrix of
  // pointers.  Each matrix is logically radix by radix, but physically
  // radix by d_counts.  Each thread is responsible for some consecutive
  // rows or columns.  Think of the rows and columns as being indexed by
  // virtual threads.  Thread i_thread performs the work of virtual
  // threads i_virtual through i_virtual + n_virtual - 1.
  uint64_t (*counts)[d_counts] = (uint64_t (*)[d_counts]) shared;
  char*    (*chunks)[d_counts] = (char*    (*)[d_counts]) &counts[radix][0];

  // STEP 1: Partition the array according to the top 'power' bits of
  // the mask. Virtual thread i is responsible for the subarray where
  // items whose top 'high' bits equal i (or ~i for reverse sorting)
  // will land. To find these subarrays, every virtual thread just adds
  // up the incoming counts (lengths). Then each virtual thread sorts
  // its own subarrays on the top 'power' bits of the mask. As a side
  // effect, it obtains the counts for its subarrays.
  int64_t i_myitems = 0;
  for (int64_t i = 0; i < i_virtual; i++)
    i_myitems += lengths[i ^ flip];
  for (int64_t i = i_virtual; i < i_virtual + n_virtual; i++) {
    int64_t n_myitems = lengths[i ^ flip];
    void* p_myitems = (char*)source + s_item * i_myitems;

    // OPTME: If the keys are uniform and n_items >> radix*radix,
    // then the final partition is close to an equitable partition. So if
    // we knew the original per-thread counts, and if they were counts on
    // all 'power' bits, it would be faster to count the intervals where
    // the new partition differs from the equitable partition and then
    // adjust the original counts.
    if (splitters == NULL) {
      const sessile_parms_t* parms = plan->parameters;
      parms->counter(n_myitems, p_myitems, parms->field, &counts[i][0], s_item);
      parms->permuter(&counts[i][0], p_myitems, parms->field, codelet_info(task));
    } else {
      const split_parms_t* parms = plan->parameters;
      parms->counter(n_myitems, p_myitems, parms->split, splitters, &counts[i][0], s_item);
      parms->permuter(&counts[i][0], p_myitems, parms->split, splitters, codelet_info(task));
    }
    i_myitems += n_myitems;

    // We now stop looking at the actual keys and think only about where
    // items live.  To deal with reversal, we can just reverse the counts.
    uint64_t c;
    for (int64_t j = 0; j < flip - j; j++)  // tricky: trivial loop if !flip
      SWAP(counts[i][j], counts[i][flip - j], c);

    // chunks[i][j] points to the items that virtual thread i must give to
    // virtual thread j, while counts[i][j] is the number of such items.
    int64_t i_chunk = 0;
    for (int64_t j = 0; j < radix; j++) {
      chunks[i][j] = (char*)p_myitems + s_item * i_chunk;
      i_chunk += counts[i][j];
    }
  }
  Loom_Barrier();

  // STEP 2: Permute items into their proper positions. In the uniform
  // case, most of the work should be in the form of swaps. Virtual thread i
  // is responsible for swapping between subarrays i and i+j mod n for all
  // 1 <= j < n/2, and also between subarrays i and i+(n/2) if i < n/2.
  for (int64_t i = i_virtual; i < i_virtual + n_virtual; i++) {
    int64_t limit = (radix >> 1) + (i < (radix >> 1));
    for (int64_t k = 1; k < limit; k++) {
      int64_t j = (i + k) & (radix-1);
      int64_t n_swaps = MIN(counts[i][j], counts[j][i]);
      usort_swap_memory(chunks[i][j], chunks[j][i], n_swaps, s_item);
      chunks[i][j] += s_item * n_swaps;
      chunks[j][i] += s_item * n_swaps;
      counts[i][j] -= n_swaps;
      counts[j][i] -= n_swaps;
    }
  }
  Loom_Barrier();  // unnecessary

  if (radix > 2) {
    // Share a mutex; this serves as a barrier
    pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_t* lock = &mutex;
    Loom_Broadcast(0, sizeof(pthread_mutex_t*), &lock);

    int64_t n_move, l_cycle;
    char* cycle[radix];
    for (int64_t i = i_virtual; i < i_virtual + n_virtual; i++)
      do {
        pthread_mutex_lock(lock);
        l_cycle = find_cycle(d_counts, radix, i, s_item,
                             counts, chunks, cycle, &n_move);
        pthread_mutex_unlock(lock);
        if (l_cycle > 0)
          usort_cycle_memory(cycle, l_cycle, n_move, s_item);
      } while (l_cycle > 0);
    Loom_Barrier();  // unnecessary
  }
}


/*** OUT-OF-PLACE PARTITIONING IN PARALLEL ***/

// This function *writes* counts[] for the field it's partitioning on.
PRIVATE void
Mobile_Partition(const usort_plan_t* plan, int64_t n, void* source, void* target,
                 const uint64_t splitters[], uint64_t counts[], void* shared)
{
  const usort_task_t* task = plan->task;
  const int64_t power = splitters
    ? ((split_parms_t*) plan->parameters)->split.power
    : ((mobile_parms_t*) plan->parameters)->field.span;
  const size_t s_item = task->s_item;
  const int64_t n_threads = loom_warp_size();
  const int64_t i_thread  = loom_thread_id();
  const int64_t radix = INT64_C(1) << power;
  const int64_t wpl = usort_words_per_line();
  const int64_t d_counts = MAX(radix, wpl);

  // Regard the shared space as a matrix of counts, of shape [n_threads][d_counts].
  uint64_t (*rawcounts)[d_counts] = (uint64_t (*)[d_counts]) shared;

  // STEP 1: The threads divide up the items evenly, and each thread
  // counts its own data.
  int64_t i_myitems = (n * i_thread) / n_threads;
  void*   p_myitems = (char*)source + s_item * i_myitems;
  int64_t n_myitems = (n * (i_thread + 1)) / n_threads - i_myitems;
  if (splitters == NULL) {
    const mobile_parms_t* parms = plan->parameters;
    parms->counter(n_myitems, p_myitems, parms->field,
                   &rawcounts[i_thread][0], s_item);
  }
  else {
    const split_parms_t* parms = plan->parameters;
    parms->counter(n_myitems, p_myitems, parms->split, splitters,
                   &rawcounts[i_thread][0], s_item);
  }
  Loom_Barrier();

  // STEP 2: Each thread accumulates counts so that it knows where its
  // items must go.  Thread 0 also fills in the counts[] array.
  void* chunks[radix];
  bool reverse = (task->flags & USORT_REVERSE);
  int64_t i_chunk = 0;
  // OPTME: could use some #ifcases action on 'reverse'
  for (int64_t i = 0, j = (radix-1) & -(uint64_t)reverse;
       i < radix; i++, j += 1 - 2*reverse) {
    uint64_t count = 0;
    for (int64_t k = 0; k < n_threads; k++) {
      if (k == i_thread)
        chunks[j] = (char*)target + s_item * i_chunk;
      count += rawcounts[k][j];
      i_chunk += rawcounts[k][j];
    }
    if (i_thread == 0)
      counts[j] = count;
  }

  // STEP 3: Each thread distributes its items to the appropriate places.
  if (splitters == NULL) {
    const mobile_parms_t* parms = plan->parameters;
    parms->dealer(n_myitems, p_myitems, chunks, parms->field, s_item);
  }
  else {
    const split_parms_t* parms = plan->parameters;
    parms->dealer(n_myitems, p_myitems, chunks, parms->split, splitters, s_item);
  }
}
