// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Test usort on a specific sorting task specified on the
// command line, or on a sequence of random tasks.
//
// Verbosity levels:
// 0 => no output unless test fails
// 1 => print the plan, print success message [default]
// 2 => also display the search for the plan


#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <string.h>
#include <unistd.h>
#include "private.h"
#ifdef LONGIS32
# define STRTOUINT64 strtoull
#else
# define STRTOUINT64 strtoul
#endif
#if ENABLE_PROFILING
extern void actimer_cleanup(void);
#endif
#define EXIT_INVALID 2


void
reject(const char* message)
{
  fprintf(stderr, "utest: %s\n", message);
  exit(EXIT_INVALID);
}

void
usage(char* prog)
{
  fprintf(stderr,
          "usage: %s [options] [values] n_items mask[0] mask[1] ...\n"
          "options: -a (fully aligned), -b (big pages), -d (disjoint), -f (fast advice),\n"
          "         -g (generic), -k (kill uniques), -m (ample target), -o (overlap),\n"
          "         -p (pare mask), -r (reverse), -u (uniform), -= (stable), -%% (compress),\n"
          //"         -@ (distrib),\n"
          "         -B (bias), -O (optimize), -P (print arrays), -Q (don't test plans),\n"
          "         -R (randomize n), -X (randomize task), -W (flush before testing)\n"
          "values:  -c n_counted, -n n_sorted, -s s_scratch, -t n_threads, -x n_thumb,\n"
          "         -z s_item,\n"
          "         -F bit_to_fix, -N n_repeats, -S seed, -T trace_depth, -V verbosity\n",
          prog);
  exit(EXIT_INVALID);
}

typedef struct utest_control {
  uint64_t seed;
  int verbosity;
  int trace;
  int fix;
  int repeats;
  bool quick;
  bool random_n;
  bool fuzz;
  bool print;
  bool bias;
  bool optimize;
  bool flush;
} control_t;

usort_task_t*
task_from_options(int argc, char *argv[], control_t* control)
{
  usort_task_t* task = malloc(sizeof(usort_task_t));
  // Default values
  task->flags = USORT_STRICT;
  task->n_items = INT64_C(1) << 24;
  task->s_item = 8;
  task->s_scratch = 0;
  task->s_extra = 0;
  task->n_threads = 1;
  task->n_sorted = 0;
  task->n_counted = 0;
  task->n_thumb = 0;

  int i;
  // unused lowercase: ehijlqvwy
  while ((i = getopt(argc, argv, "abc:dfgkmn:oprs:t:ux:z:=%@BF:N:OPQRS:T:V:XW")) != -1)
    switch (i) {
    case 'a': task->flags |= USORT_FULLYALIGNED; break;
    case 'b': task->flags |= USORT_BIGPAGES; break;
    case 'c': task->n_counted = atoi(optarg); break;
    case 'd': task->flags |= USORT_DISJOINT; break;
    case 'f': task->flags |= USORT_FASTADVICE; break;
    case 'g': task->flags |= USORT_GENERIC; break;
    case 'k': task->flags |= USORT_KILLUNIQUES; break;
    case 'm': task->flags |= USORT_AMPLETARGET; break;
    case 'n': task->n_sorted = atoi(optarg); break;
    case 'o': task->flags |= USORT_OVERLAP; break;
    case 'p': task->flags |= USORT_PAREMASK; break;
    case 'r': task->flags |= USORT_REVERSE; break;
    case 's': task->s_scratch = strtoul(optarg, NULL, 0); break;
    case 't': task->n_threads = atoi(optarg); break;
    case 'u': task->flags |= USORT_UNIFORM; break;
    case 'x': task->n_thumb = atoi(optarg); break;
    case 'z': task->s_item = strtoul(optarg, NULL, 0); break;
    case '=': task->flags |= USORT_STABLE; break;
    case '%': task->flags |= USORT_COMPRESS; break;
    case '@': task->flags |= USORT_DISTRIBUTE; break;
    case 'B': control->bias = true; break;
    case 'F': control->fix = atoi(optarg); break;
    case 'N': control->repeats = atoi(optarg); break;
    case 'O': control->optimize = true; break;
    case 'P': control->print = true; break;
    case 'Q': control->quick = true; break;
    case 'R': control->random_n = true; break;
    case 'S': control->seed = strtoul(optarg, NULL, 0); break;
    case 'T': control->trace = atoi(optarg); break;
    case 'V': control->verbosity = atoi(optarg); break;
    case 'X': control->fuzz = true; break;
    case 'W': control->flush = true; break;
    default: usage(argv[0]); break;
    }

  if (optind < argc) {
    char* endptr;
    task->n_items = strtoul(argv[optind++], &endptr, 0);
    switch (*endptr) {
    case 0: break;
    case 'k': case 'K': task->n_items <<= 10; break;
    case 'm': case 'M': task->n_items <<= 20; break;
    case 'g': case 'G': task->n_items <<= 30; break;
    default:
      fprintf(stderr, "utest: number of items could not be parsed\n");
      usage(argv[0]);
      break;
    }
  }
  else if (!control->fuzz) {
    fprintf(stderr, "utest: number of items to sort is missing\n");
    usage(argv[0]);
  }

  int n_words = mask_words(task);
  task->n_words = n_words;
  task = realloc(task, task_size(task));
  if (optind == argc)
    for (i = 0; i < n_words; i++)
      task->mask[i] = ~UINT64_C(0);
  else if (argc - optind > n_words)
    reject("too many mask words provided");
  else {
    memset(task->mask, 0, n_words * sizeof(uint64_t));
    bool allzero = true;
    for (i = 0; i < argc - optind; i++) {
      task->mask[i] = STRTOUINT64(argv[optind+i], NULL, 16);
      allzero &= (task->mask[i] == 0);
    }
    size_t s_tail = 1 + (task->s_item-1 & 7);
    task->mask[n_words - 1] &= (BIGEND ? _maskl(8*s_tail) : _maskr(8*s_tail));
    allzero &= (task->mask[n_words-1] == 0);
    if (allzero)
      reject("mask is entirely zero");
  }

  // We could do even more error checking here
  if (task->n_counted > mask_initial_run(task))
    reject("too many count bits for mask");
  if (task->n_thumb > mask_initial_run(task))
    reject("too many thumb bits for mask");
  if ((task->flags & USORT_COMPRESS) && !task->mask[0])
    reject("cannot compress away more than one word");

  task->s_output = task->s_item;
  if (task->flags & USORT_COMPRESS) {
    task->s_output -= mask_trim_bytes(task);
    if (task->s_output == 0)
      reject("compressed sorting destroys all data");
  }

#if !ENABLE_PARALLEL
  if (task->n_threads > 1 && control->verbosity > 0)
    printf("utest: ignoring -t%d due to --disable-parallel\n", task->n_threads);
  task->n_threads = 1;
#endif

  task->x_items = task->n_items;
  task_normalize_flags(task);
  return task;
}


usort_task_t*
random_task(control_t* control, brand_t* state, int64_t lg_items)
{
  // Choose a random size, emphasizing small and natural sizes
  int64_t clear = (1 << (brand(state) & 3)) - 1;
  size_t s_item = (1 + (brand(state) & 63) % 40 + clear) &~ clear;
  int64_t n_words = (s_item + 7) >> 3;
  usort_task_t* task = calloc(1, sizeof(usort_task_t) + n_words * sizeof(uint64_t));
  task->n_words = n_words;
  task->s_item = s_item;

  int64_t n_runs = 1 + (brand(state) & 7);
  size_t s_tail = 1 + (s_item-1 & 7);
  do {
    for (int64_t i = 0; i < n_runs; i++) {
      int64_t i_word = brand(state) % n_words;
      int64_t low = brand(state) & 63;
      int64_t high = brand(state) & 63;
      if (low > high)
        low ^= high, high ^= low, low ^= high;
      task->mask[i_word] ^= _maskr(high+1) ^ _maskr(low);
    }
    task->mask[n_words-1] &= (BIGEND ? _maskl(8*s_tail) : _maskr(8*s_tail));
  } while (mask_density(task) == 0);

  task->flags = brand(state) &
    (USORT_UNIFORM | USORT_KILLUNIQUES |
     USORT_AMPLETARGET | USORT_COMPRESS | USORT_DISJOINT | USORT_OVERLAP |
     USORT_FULLYALIGNED | USORT_REVERSE | USORT_STABLE | USORT_GENERIC);
  if ((task->flags & USORT_DISJOINT) && (task->flags & USORT_OVERLAP))
    task->flags &= ~(USORT_DISJOINT | USORT_OVERLAP);
  if (!(task->flags & USORT_DISJOINT))
    task->flags &= ~USORT_AMPLETARGET;
  task->flags |= USORT_STRICT;

  if (lg_items > 5)
    lg_items = 5 + (brand(state) % (lg_items - 4));
  uint64_t junk = brand(state);
  task->n_items = (junk << _leadz(junk)) >> (64 - lg_items);
  task->x_items = task->n_items;
  // Maximum scratch is max(64 << lg_items, n_items * s_item) bytes
  if (brand(state) & 3)
    task->s_scratch = (size_t)1 << (3 + brand(state) % (lg_items + 4));
  else
    task->s_scratch = task->n_items * s_item;
  task->s_extra = 0;

  int limit = mask_initial_run(task);
  limit = MIN(limit, lg_items);
  junk = brand(state);
  task->n_counted = (junk & 3) ? 0 : 1 + ((junk>>2) % limit);
  junk = brand(state);
  task->n_thumb = (junk & 3) ? 1 + ((junk>>2) % limit) : 0;
  junk = brand(state);
#if ENABLE_PARALLEL
  task->n_threads = (junk & 1) ? 1 : 2 + (junk & 14);
#else
  task->n_threads = 1;
#endif
  size_t s_head = mask_trim_bytes(task);
  if (s_head == 0 || s_head >= s_item)
    task->flags &= ~USORT_COMPRESS;
  task->s_output = s_item - (task->flags & USORT_COMPRESS ? s_head : 0);

  // Avoid unsupported combinations of options
  bool oop_ok = (task->flags & USORT_AMPLETARGET)
    || (scratch_size_max(task) >= task->n_items * s_item);
  if (!oop_ok)
    task->flags &= ~USORT_STABLE;
  if (!(task->flags & USORT_UNIFORM))
    task->flags &= ~USORT_KILLUNIQUES;

  task_normalize_flags(task);
  return task;
}


void*
malloc_aligned(size_t size, size_t align)
{
  void* pointer = NULL;
  int err = posix_memalign(&pointer, MAX(align, sizeof(void*)), size);
  assert(err == 0 || err == ENOMEM);
  return pointer;
}

bool
test_plan(const usort_plan_t* plan, control_t* control, brand_t* state)
{
  const usort_task_t* task = plan->task;
  uint64_t *precounts = NULL;
  uint64_t shiftedmask[task->n_words];
  bool success = false;
  // Base pointers
  void* b_source = NULL;
  void* b_target = NULL;
  void* b_work = NULL;
  uint64_t* thumb = NULL;

  // Construct the necessary arrays
  size_t s_item = task->s_item;
  size_t s_array = s_item * task->n_items;
  size_t* s_align = plan->sorter->s_align;
  void* source = NULL;
  void* work = NULL;
  void* target = NULL;

  // Source array
  size_t s_srcalign = s_align[loc_SOURCE];
  if (task->flags & USORT_OVERLAP)
    s_srcalign = MAX(s_srcalign, s_align[loc_TARGET]);
  size_t s_offset = (task->flags & USORT_OVERLAP) ? s_item : (size_t)0;
  b_source = malloc_aligned(s_array + s_srcalign + s_offset, s_srcalign);
  source = (char*)b_source + s_srcalign + s_offset;

  // Target array
  if (task->flags & USORT_DISJOINT) {
    size_t s_tgtalign = s_align[loc_TARGET];
    size_t s_target = (task->flags & USORT_AMPLETARGET) ? task->s_item : task->s_output;
    b_target = malloc_aligned(task->n_items * s_target + s_tgtalign, s_tgtalign);
    target = b_target + s_tgtalign;
  }
  else {
    b_target = b_source;
    target = (char*)source - s_offset;
  }

  // Work array (we don't know the actual number of items yet)
  size_t s_work = scratch_size_max(task);
  if (s_work > 0) {
    size_t s_wrkalign = s_align[loc_WORK];
    b_work = malloc_aligned(s_work + s_wrkalign, s_wrkalign);
    work = (char*)b_work + s_wrkalign;
  }

  if (b_source == NULL || b_target == NULL || (s_work > 0 && b_work == NULL)) {
    printf("error preparing test: out of memory\n");
    goto done;
  }

  // Prepare the input array
  int64_t n = control->random_n ? 1 + (brand(state) % task->n_items) : task->n_items;
  usort_scribble(n * s_item, source, state, control->bias);

  int fix = control->fix;
  if (fix >= 0 && fix < 8*task->s_item) {
    int64_t byte = (fix >> 3) ^ (7 * BIGEND);
    uint8_t bit = 1 << (fix & 7);
    for (int64_t i = 0; i < n; i++) {
      uint8_t* p = (uint8_t*)source + i * task->s_item + byte;
      *p |= bit;
    }
  }
  if (n < task->n_items)
    memset((char*)source + n * s_item, 0, (task->n_items - n) * s_item);
  uint64_t checksum = usort_checksum(task->s_item, n, source, task->s_item - task->s_output);
  if (control->print)
    usort_array_print(task->s_item, n, source);

  // Precount if required
  if (task->n_counted > 0) {
    usort_bitfield_t field = mask_top_field(task, task->n_counted);
    // Use a different counting codelet if possible
    usort_task_t* phantom_data = task_copy(task);
    phantom_data->flags ^= USORT_GENERIC;
    count_bitfield_f* counter = usort_codelet_count_bitfield(phantom_data, field);
    free(phantom_data);

    if (counter == NULL) {
      printf("error preparing testing: cannot form counts\n");
      goto done;
    }

    precounts = malloc(sizeof(uint64_t) << task->n_counted);
    (*counter)(n, source, field, precounts, task->s_item);
  }

  // Initialize loom (because sorter is strict)
  if (task->n_threads > 1) {
    int err = loom_create(task->n_threads, 0);
    if (err) {
      printf("unable to create %d threads\n", task->n_threads);
      goto done;
    }
  }

  // TRY TO SORT
  if (task->n_thumb > 0 &&
      (!control->fuzz || (task->flags & USORT_COMPRESS) || !(brand(state) & 3))) {
    thumb = malloc(sizeof(uint64_t) * ((INT64_C(1) << task->n_thumb) + 1));
    if (thumb == NULL) {
      printf("error preparing test: out of memory\n");
      goto done;
    }
  }
  int64_t result;
  result = usort_sort_expert(plan->sorter, n, precounts, source, target, work, thumb);
  if (result < 0) {
    printf("error executing plan: %s\n", usort_error_string(result));
    goto done;
  }

  // Finalize loom
  if (task->n_threads > 1)
    loom_destroy(LOOM_CLEANUP);

  // Do some tests
  bool reverse = (task->flags & USORT_REVERSE);
  bool cull = (task->flags & USORT_KILLUNIQUES);
  size_t behead = task->s_item - task->s_output;
  if (cull ? (result > n) : (result != n)) {
    printf("sorting failure: got back %" PRId64 " items\n", result);
    goto done;
  }
  if (s_item * (task->n_items - n) >= 8) {
    uint64_t zero = 0;
    if (memcmp(&zero, (char*)source + n * s_item, 8) != 0) {
      printf("sorting failure: sentinel was overwritten\n");
      goto done;
    }
  }
  if (!cull && checksum != usort_checksum(task->s_output, n, target, 0)) {
    printf("sorting failure: checksum changed\n");
    if (control->print)
      usort_array_print(task->s_output, n, target);
    goto done;
  }
  if (cull) {
    n = result;
    if (control->verbosity > 0)
      printf("Got back %" PRId64 " items\n", n);
  }

  // Prepare to examine the output array
  if (behead) {
    size_t s_item = task->s_output;
    memcpy(shiftedmask, task->mask, task->n_words * sizeof(uint64_t));
    usort_shift_slowly(1, s_item, task->s_item - s_item, shiftedmask);
  }

  // Check the thumb index
  int64_t bad = 0;
  if (task->n_thumb > 0 && thumb != NULL && behead < 8) {
    int n_valid = task->n_thumb;
    if (behead)
      n_valid -= _popcnt(BIGEND ? task->mask[0] & _maskl(8*behead)
                         : task->mask[0] >> 8*(MIN(8,task->s_item) - behead));
    bad = usort_check_index(task->n_thumb, n_valid, thumb, task->s_output, n, target,
                            (behead ? shiftedmask : task->mask), reverse);
    if (bad < 0) {
      printf("index error: %s\n", usort_error_string(bad));
      printf("thumb[0:2] = %" PRIu64 ", %" PRIu64 ", %" PRIu64 "\n",
             thumb[0], thumb[1], thumb[2]);
    }
    else if (bad > 0) {
      printf("index error: thumb[%" PRId64 "]=%" PRIu64 " is wrong\n", bad, thumb[bad]);
      if (control->print)
        usort_array_print(task->s_output, n, target);
    }
    if (bad)
      goto done;
  }

  // Check for sorted order
  bad = 0;
  if (behead) {
    size_t s_item = task->s_output;
    assert(thumb != NULL);
    for (int64_t i = 0; !bad && i < (INT64_C(1) << task->n_thumb); i++) {
      bad = usort_unsorted(s_item, thumb[i+1] - thumb[i],
                           (char*)target + thumb[i] * s_item, shiftedmask, reverse);
      if (bad)
        bad += thumb[i];
    }
  }
  else
     bad = usort_unsorted(task->s_output, n, target, task->mask, reverse);
  if (bad) {
    printf("sorting failure: items #%" PRId64 " and #%" PRId64
           " are out of order\n", bad-1, bad);
    usort_array_print(task->s_output, 2, (char*)target + (bad-1)*task->s_output);
    goto done;
  }

  success = true;

 done:
  free(thumb);
  free(precounts);
  free(b_work);
  if (b_target != b_source)
    free(b_target);
  free(b_source);
  return success;
}


bool
test_task(usort_task_t* task, control_t* control, brand_t* state)
{
  usort_sorter_t* sorter = NULL;
  usort_plan_t* plan = NULL;
  bool ok = true;
  int64_t result;
  int verbosity = control->verbosity;

  if (verbosity > 0 && control->fuzz)
    task_print(&fprintf_adapter, (void*)stdout, task, 1, 2);
  if (control->flush)
    fflush(stdout);

  sorter = sorter_create();
  sorter->trace = control->trace;
  sorter->options = task->flags | !control->optimize * USORT_MINDLESS;
  if (control->verbosity > 0 && (!control->fuzz ||
                                 !(task->flags & USORT_UNIFORM) ||
                                 (control->fix < 0 && !control->bias)))
    sorter->options |= USORT_VERBOSE;
  sorter_set_align(sorter, task);

  result = plan_create_standard(sorter, task, &plan, 0, MAX(verbosity-1, 0));
  if (result < 0) {
    printf("error creating plan: %s\n", usort_error_string(result));
    free(task);
    return false;
  }
  if (result > 0 && verbosity > 0)
    printf("plan creation return code: %" PRId64 "\n", result);
  if (verbosity > 0 && !control->fuzz) {
    plan_print(&fprintf_adapter, (void*)stdout, plan, 2, 2);
    printf("\n");
  }
  sorter->plan = plan;

  if (! control->quick) {
    if (verbosity && control->fix >= 0)
      printf("Fixing bit %d of each item to 1\n", control->fix);
    for (int loop = 0; ok && loop < control->repeats; loop++)
      ok = test_plan(plan, control, state);
    if (verbosity == 0 && control->fuzz && !ok)
      task_print(&fprintf_adapter, (void*)stdout, task, 1, 2);
  }

  sorter_destroy(sorter);
  return ok;
}


int
main(int argc, char *argv[])
{
  bool ok = true;
  brand_t state;
  control_t control = { .seed = 1, .verbosity = 1, .quick = false, .trace = 0,
                        .fix = -1, .repeats = 1, .random_n = false, .fuzz = false,
                        .print = false, .bias = false, .optimize = false,
                        .flush = false };
  usort_task_t* task = task_from_options(argc, argv, &control);
  brand_init(&state, control.seed);

  if (control.fuzz) {
    if (control.verbosity) {
      char host[256] = { 0 };
      gethostname(host, 255);
      printf("Running on %s with seed %" PRIu64 "\n", host, control.seed);
    }
    int64_t lg_items = FLOOR_LOG2(task->n_items);
    free(task);
    int iterations = control.repeats;
    control.repeats = 1;
    for (int loop = 0; ok && loop < iterations; loop++) {
      task = random_task(&control, &state, lg_items);
      ok = test_task(task, &control, &state);
      if (control.verbosity && loop % 100 == 99)
        fflush(stdout);
    }
  }
  else
    ok = test_task(task, &control, &state);

  if (ok && (control.verbosity > 0 || control.fuzz))
    printf("Test succeeded\n");

  // Clean up to check for memory leaks
  usort_cleanup();
#if ENABLE_PROFILING
  actimer_cleanup();
#endif
  return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
