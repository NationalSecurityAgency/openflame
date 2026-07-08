// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Implements the public usort API, except for the legacy
// functions like usortx.


#include <assert.h>
#include <errno.h>
#include <string.h>
#include "private.h"

const char usort_version[] = VERSION;


/*** PAREMASK FUNCTIONALITY ***/

static void*
paremask_serial(const usort_sorter_t* sorter, int64_t n_items, void* array,
                void* model, uint64_t* newmask)
{
  const usort_task_t* task = sorter->plan->task;
  memcpy(newmask, task->mask, task->n_words * sizeof(uint64_t));
  (*sorter->comparer)(n_items, array, model, newmask, task->s_item);
  return NULL;
}

LOOMIFY_SERIAL(static, paremask_serial, const usort_sorter_t*, sorter,
               int64_t, n_items, void*, array, void*, model,
               uint64_t*, newmask);

static void*
paremask(const usort_sorter_t* sorter, int64_t n_items, void* array,
         uint64_t* newmask, bool onethread)
{
  const usort_task_t* task = sorter->plan->task;

  if (onethread)
    paremask_serial(sorter, n_items, array, array, newmask);
  else {
    int n_threads = loom_warp_size();
    size_t s_item = task->s_item;
    int w = task->n_words;
    uint64_t masks[n_threads][w];
    for (int i = 0; i < n_threads; i++) {
      int64_t i_start = (i * n_items) / n_threads;
      int64_t n_local = ((i+1) * n_items) / n_threads - i_start;
      void* subarray = (char*)array + i_start * s_item;
      loom_enqueue_serial(1, LOOM_TASK(paremask_serial,
                                       sorter, n_local, subarray, array, &masks[i][0]));
    }
    loom_wait();
    memset(newmask, 0, w * sizeof(uint64_t));
    for (int i = 0; i < n_threads; i++)
      for (int j = 0; j < w; j++)
        newmask[j] |= masks[i][j];
  }

  return NULL;
}


/*** PUBLIC FUNCTIONS BEGIN HERE ***/

int64_t
usort_create(int64_t        n_items,
             size_t         s_item,
             const uint64_t mask[],
             size_t         s_scratch,
             uint64_t       options,
             usort_t**      p_sorter)
{
  int n_threads, n_thumb, n_counted;
  int64_t i, n_words;

  // Initialize the sorter to NULL in case something goes wrong
  if (p_sorter == NULL)
    return USORT_NONSENSE;
  *p_sorter = NULL;

  // Check the arguments
  if (options &~ USORT_KNOWNOPTIONS)
    return USORT_BADOPTION;
  if ((options & USORT_STABLE) && (options & USORT_UNSTABLE))
    return USORT_OPTIONCONFLICT;
  if ((options & (USORT_UNIFORM|USORT_COMPRESS)) && (options & USORT_PAREMASK))
    return USORT_OPTIONCONFLICT;
  if ((options & USORT_AMPLETARGET) && !(options & (USORT_DISJOINT|USORT_OVERLAP)))
    return USORT_STRAYOPTION;
  n_threads = (options / USORT_THREADS(1)) & 0xFFF;
#if ENABLE_PARALLEL
  if (n_threads > USORT_MAXTHREADS)
    return USORT_BADTHREADS;
  n_threads += (n_threads == 0);
#else
  if (n_threads > 1 && (options & USORT_STRICT))
    return USORT_UNSUPPORTED;
  n_threads = 1;
#endif
  n_thumb = (options / USORT_THUMBBITS(1)) & 0xFF;
  if (n_thumb > USORT_MAXTHUMBBITS)
    return USORT_BADTHUMBBITS;
  n_counted = (options / USORT_COUNTBITS(1)) & 0xFF;
  if (n_counted > USORT_MAXCOUNTBITS)
    return USORT_BADCOUNTBITS;
  if (n_items < 0)
    return USORT_NONSENSE;
  if (s_item == 0 || s_item > UINT16_MAX)
    return USORT_BADITEMSIZE;

  // Check the mask
  if (mask == NULL)
    return USORT_ZEROMASK;
  n_words = (s_item + 7) >> 3;
  {
    uint64_t odd = s_item & 7;
    uint64_t ignore = odd ? (BIGEND ? _maskr(8*(8-odd)) : _maskl(8*(8-odd))) : 0;
    for (i = 0; i < n_words; i++)
      if (mask[i] &~ (i == n_words-1 ? ignore : 0))
        break;
    if (i == n_words)
      return USORT_ZEROMASK;
  }
  int run = word_initial_run(mask[i]);
  if (n_thumb > run)
    return USORT_BADTHUMBBITS;
  if (n_counted > run)
    return USORT_BADCOUNTBITS;
  if (options & USORT_COMPRESS) {
    if (n_thumb <= 0 || mask[0] == 0)
      return USORT_CANNOTCOMPRESS;
    if (n_words == 1) {
      uint64_t mask0 = BIGEND ? (mask[0] >> 8*(8-s_item)) : (mask[0] & _maskr(8*s_item));
      if (_popcnt(mask0) == n_thumb && (mask0 & 1))
        return USORT_CANNOTCOMPRESS;
    }
  }

  // Check for various unsupported features
  if (options & USORT_DISTRIBUTE)
    return USORT_UNIMPLEMENTED;

  // Start building the sorter and the task
  usort_sorter_t* sorter = sorter_create();
  if (sorter == NULL)
    return USORT_OUTOFMEMORY;
  sorter->options = options;

  int64_t result = 0;
  usort_task_t* task = malloc(sizeof(usort_task_t) + n_words * sizeof(uint64_t));
  if (task == NULL) {
    result = USORT_OUTOFMEMORY;
    goto failure;
  }
  task->flags     = options & USORT_TASKFLAGS;
  task->n_items   = n_items;
  task->x_items   = n_items;
  task->s_scratch = s_scratch;
  task->s_extra   = 0;
  task->s_item    = s_item;
  task->s_output  = task->s_item;
  task->n_threads = n_threads;
  task->n_sorted  = 0;
  task->n_counted = n_counted;
  task->n_thumb   = n_thumb;
  task->n_words   = n_words;
  task->mask[n_words-1] = 0;
  memcpy(task->mask, mask, s_item);
  if (task->flags & USORT_COMPRESS)
    task->s_output -= mask_trim_bytes(task);
  task_normalize_flags(task);

  sorter_set_align(sorter, task);

  if (options & USORT_PAREMASK) {
    sorter->comparer = usort_codelet_compare_mask(task);
    if (sorter->comparer == NULL) {
      result = USORT_UNIMPLEMENTED;
      goto failure;
    }
  }

  // Formulate a plan, and we're done
  result = plan_optimize(sorter, task, &sorter->plan);
  if (result >= 0) {
#if ENABLE_PROFILING
    if (options & USORT_PROFILE)
      plan_prepare_timers(sorter->plan, 0);
#endif
    *p_sorter = sorter;
    return scratch_size_max(task);
  }

 failure:
  free(task);
  sorter_destroy(sorter);
  return result;
}


void
usort_destroy(usort_t* sorter)
{
  if (sorter)
    sorter_destroy(sorter);
}


static const char* usort_errors[] = {
  [0] = "error code is not known to usort",
  [-USORT_NONSENSE] = "parameters made no sense",
  [-USORT_BADITEMSIZE] = "item size not supported",
  [-USORT_BADALIGNMENT] = "data or scratch pointer not properly aligned",
  [-USORT_BADARRANGEMENT] = "input and output arrays not properly arranged",
  [-USORT_BADCOMPILE] = "bizarre pointer or structure sizes have ruined usort",
  [-USORT_BADMASK] = "cannot compress away all the data, or more than one word",
  [-USORT_BADOPTION] = "unrecognized option",
  [-USORT_BADSCRATCH] = "scratch array overlaps input or output",
  [-USORT_BADSORTER] = "sorter is corrupt or destroyed",
  [-USORT_BADCOUNTBITS] = "excessive number of count bits requested",
  [-USORT_BADTHREADS] = "excessive number of threads requested",
  [-USORT_BADTHUMBBITS] = "excessive number of thumb bits requested",
  [-USORT_BADWARP] = "serial interface called by a parallel loom task",
  [-USORT_CANNOTFIT] = "cannot sort using only the specified amount of memory",
  [-USORT_NOCOUNTS] = "array of counts was promised and not supplied",
  [-USORT_NOLOOM] = "loom is not operating",
  [-USORT_OPTIONCONFLICT] = "conflicting options were given",
  [-USORT_OUTOFMEMORY] = "out of memory",
  [-USORT_STRAYOPTION] = "a given option requires another option that was missing",
  [-USORT_TOOFEWTHREADS] = "number of available threads is smaller than expected",
  [-USORT_TOOMANYITEMS] = "number of items is larger than expected",
  [-USORT_UNIMPLEMENTED] = "a requested option or feature has not been implemented yet",
  [-USORT_UNSUPPORTED] = "a requested option was disabled in this build of usort",
  [-USORT_ZEROMASK] = "mask is NULL or entirely zero",
  [-USORT_BADPLAN] = "internal error: invalid plan",
  [-USORT_BADTACTIC] = "internal error: a tactic rejected its own arguments",
  [-USORT_BADINDEXSTART] = "index does not begin with zero",
  [-USORT_BADINDEXEND] = "index does not end with the number of items",
  [-USORT_INDEXDECREASE] = "index is out of order",
  [-USORT_RECURSION] = "plan search entered apparently infinite recursion",
};

const char*
usort_error_string(int64_t error)
{
  if (error >= 0)
    return "nonnegative return values indicate success";
  if (-error >= sizeof(usort_errors)/sizeof(const char*))
    error = 0;
  const char* message = usort_errors[-error];
  // Allow for holes in the set of error codes
  return (message == NULL) ? usort_errors[0] : message;
}


int64_t
usort_get_scratch_size(usort_t* sorter, int64_t n_items)
{
  if (sorter == NULL || n_items < 0)
    return USORT_NONSENSE;
  const usort_task_t* task = sorter->plan->task;
  if (n_items > task->n_items)
    return USORT_TOOMANYITEMS;
  return (int64_t) scratch_size(task, n_items);
}


void
usort_pack(int64_t n_items, size_t s_item, uint64_t* source, void* target)
{
  if (n_items <= 0 || s_item == 0)
    return;
  if ((s_item & 7) == 0)
    memcpy(target, source, n_items * s_item);
  else {
    const usort_packer_t* packer = usort_codelet_packer(0, n_items, s_item);
    (*packer->pack)(n_items, source, target, s_item);
  }
}


void
usort_unpack(int64_t n_items, size_t s_item, void* source, uint64_t* target)
{
  if (n_items <= 0 || s_item == 0)
    return;
  if ((s_item & 7) == 0)
    memcpy(target, source, n_items * s_item);
  else {
    const usort_packer_t* packer = usort_codelet_packer(0, n_items, s_item);
    (*packer->unpack)(n_items, source, target, s_item);
  }
}


// Choose a smaller amount of scratch space if possible
static size_t
smaller_scratch(const usort_task_t* task, int64_t n_items, int n_threads,
                size_t s_work)
{
  if (task->flags & USORT_AMPLETARGET)
    return 0;
  if (task->flags & USORT_STABLE)
    return n_items * task->s_item;
  size_t s_cache = n_threads * (usort_cache_per_core() >> 1);
  if (s_cache < s_work)
    return s_cache;
  s_work >>= 2;
  // If less than 16 KiB per core, might as well be zero
  return (s_work < (size_t)n_threads << 14) ? (size_t)0 : s_work;
}

int64_t
usort_sort_expert(usort_t* sorter,
                  int64_t n_items,
                  const uint64_t counts[],
                  void* source,
                  void* target,
                  void* work,
                  uint64_t thumb[])
{
  int64_t result = 0;
  bool toofewthreads = false;
  bool differentmask = false;
  bool shrunkenwork = false;
  bool misplaced = false;
  bool toomanyitems;
  
  // Initial checks
  if (sorter == NULL || n_items < 0 ||
      (n_items > 0 && (source == NULL || target == NULL)))
    return USORT_NONSENSE;
  if (sorter->plan == NULL)
    return USORT_BADSORTER;
  const usort_task_t* task = sorter->plan->task;
  if (task->n_counted > 0 && counts == NULL)
    return USORT_NOCOUNTS;
  bool strict = (sorter->options & USORT_STRICT);
  toomanyitems = (n_items > task->n_items);
  if (strict && toomanyitems)
    return USORT_TOOMANYITEMS;
  bool misaligned = ((intptr_t)source & sorter->s_align[loc_SOURCE]-1)
    || ((intptr_t)target & sorter->s_align[loc_TARGET]-1)
    || ((intptr_t)work & sorter->s_align[loc_WORK]-1);
  if (misaligned && (strict || (((intptr_t)source | (intptr_t)target | (intptr_t)work) & 7)))
    return USORT_BADALIGNMENT;
  bool above = ((char*)target >= (char*)source + n_items * task->s_item);
  if ((char*)target > (char*)source && !above)
    return USORT_BADARRANGEMENT;
  if (!(task->flags & (USORT_DISJOINT|USORT_OVERLAP)))
    misplaced = (source != target);
  else if (task->flags & USORT_DISJOINT) {
    size_t s_avail = (task->flags & USORT_AMPLETARGET) ? task->s_item : task->s_output;
    bool below = ((char*)source >= (char*)target + n_items * s_avail);
    misplaced = !above && !below;
  }
  if (misplaced && strict)
    return USORT_BADARRANGEMENT;
  // Check whether the workspace overlaps the source or target
  if (work != NULL) {
    size_t s_work = scratch_size(task, n_items);
    if (usort_overlap(n_items * task->s_item, source, s_work, work))
      return USORT_BADSCRATCH;
    if (target != source) {
      size_t s_target = !(sorter->options & USORT_AMPLETARGET) ? n_items * task->s_output
        : n_items * task->s_item + (-(uintptr_t)target & task->m_align);
      if (usort_overlap(s_target, target, s_work, work))
        return USORT_BADSCRATCH;
    }
  }

  // Create loom if necessary
  bool loom_created = false;
  int n_threads = task->n_threads;
  if (n_threads > 1) {
    int loom_threads;
    if (! loom_exists()) {
      if (strict)
        return USORT_NOLOOM;
      int error = loom_create(n_threads, 0);
      loom_created = (error == 0 || error == LOOM_PARTIAL);
      loom_threads = loom_created ? loom_warp_size() : 1;
      assert(!loom_created || loom_threads > 1);
    }
    else {
      if (loom_exists() != LOOM_SERIAL_WARP)
        return USORT_BADWARP;
      loom_threads = loom_warp_size();
      if (strict && loom_threads < n_threads)
        return USORT_TOOFEWTHREADS;
    }
    toofewthreads = (loom_threads < n_threads);
    n_threads = loom_threads;
  }

  // FROM HERE ON, CANNOT RETURN WITHOUT CLEANING UP

  // Deal with the paremask option
  usort_task_t* newtask = NULL;
  if (sorter->options & USORT_PAREMASK) {
    uint64_t newmask[task->n_words];
    paremask(sorter, n_items, source, newmask, (n_threads == 1));
    differentmask = (memcmp(newmask, task->mask, task->n_words * sizeof(uint64_t)) != 0);
    if (differentmask) {
      newtask = task_copy(task);
      memcpy(newtask->mask, newmask, task->n_words * sizeof(uint64_t));
      task_normalize_flags(newtask);
    }
  }

  // Allocate work space if necessary
  size_t s_work = scratch_size(task, n_items);
  bool allocate = (work == NULL && s_work > 0);
  while (allocate && !result) {
    size_t s_align = MAX(sorter->s_align[loc_WORK], sizeof(void*));
    int error = posix_memalign(&work, s_align, s_work);
    if (!error)
      break;
    else if (error != ENOMEM)
      result = USORT_BADSORTER;
    else if (strict)
      result = USORT_OUTOFMEMORY;
    else {
      size_t s_smaller = smaller_scratch(task, n_items, n_threads, s_work);
      if (s_smaller >= s_work)
        result = USORT_OUTOFMEMORY;
      else {
        s_work = s_smaller;
        shrunkenwork = true;
        allocate = (s_work > 0);
      }
    }
  }

  // Replan if necessary
  usort_plan_t* plan = sorter->plan;
  bool replan = (result == 0) &&
    (toomanyitems | misaligned | misplaced | toofewthreads | differentmask | shrunkenwork);
  if (replan) {
    if (newtask == NULL)
      newtask = task_copy(task);
    if (misaligned)
      newtask->flags &= ~USORT_FULLYALIGNED;
    if (misplaced)
      task_set_motion(newtask, false, false, true);
    newtask->flags |= USORT_FASTADVICE;
    newtask->n_items = n_items;
    newtask->x_items = n_items;
    newtask->s_scratch = s_work;
    newtask->s_extra = 0;
    newtask->n_threads = n_threads;
    plan = NULL;
    result = plan_optimize(sorter, newtask, &plan);
    if (result < 0 && misplaced)
      result = USORT_BADARRANGEMENT;
  }

  // Execute the plan, dealing with the thumb index
  if (result == 0) {
    bool do_thumb = (task->n_thumb > 0) && (thumb != NULL);
    if (do_thumb)
      thumb[0] = 0;
    result = usort_execute(plan, n_items, source, target, work, counts, thumb);
    if (do_thumb && result >= 0)
      thumb[INT64_C(1) << task->n_thumb] = result;
  }

  if (replan) {
    if (plan)
      plan_destroy(plan);
    else
      free(newtask);
  }

  if (allocate)
    free(work);

  if (loom_created)
    loom_destroy(0);

  return result;
}


int64_t
usort_sort(usort_t* sorter,
           int64_t n_items,
           void* array,
           void* scratch)
{
  return usort_sort_expert(sorter, n_items, NULL, array, array, scratch, NULL);
}

void
usort_cleanup(void)
{
  prng_cleanup();
}
