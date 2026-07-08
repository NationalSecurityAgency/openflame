// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Omnibus header included by most source files; aggregates the
// necessary declarations that are internal to USort.


#ifndef USORT_PRIVATE_H
#define USORT_PRIVATE_H

// Compile amalgamation with -DPRIVATE=static
#ifndef PRIVATE
#define PRIVATE extern
#define UGLOBAL
#else
#define UGLOBAL PRIVATE
#endif

#if HAVE_CONFIG_H
# include "config.h"
#endif

#include <inttypes.h>
#ifdef HAVE_PTHREAD
# include <pthread.h>
#endif
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

#include "bitops.h"
#if ENABLE_PARALLEL
# include "loom.h"
#else
# include "noloom.h"
#endif
#include "usort.h"

#define MIN(a,b) ((a) < (b) ? (a) : (b))
#define MAX(a,b) ((a) > (b) ? (a) : (b))
#define MIN3(a,b,c) ((a) < (b) && (a) < (c) ? (a) : MIN(b,c))
#define MAX3(a,b,c) ((a) > (b) && (a) > (c) ? (a) : MAX(b,c))
#define SWAP(a,b,c) (c = a, a = b, b = c)
#define FLOOR_LOG2(n) (63 - (int64_t)_leadz((uint64_t)(n)))
#ifdef M64_BIG_ENDIAN
# define BIGEND 1
#else
# define BIGEND 0
#endif

// Deal with possible absence of _divbymul functions.  This should not
// be necessary with recent versions of bitops.h.
#if !BITOPS_HAVE_INT_MULT_UPPER && !defined(_int_mult_upper)

typedef uint64_t divbymul_t;

static BITOPS_NOWARN
int64_t _divbymul_prep(uint64_t divisor, divbymul_t *div)
{ *div = divisor; return 0; }

static BITOPS_NOWARN
uint64_t _divbymul63(uint64_t numerator, divbymul_t div)
{ return numerator / div; }

#endif


/*** HIGH-LEVEL SORTING TASKS ***/

typedef struct usort_tactic usort_tactic_t;
typedef int printer_f(void* target, const char* format, ...);

// Private options, only available by manipulating a task or sorter:
// Use only generic codelets
#define USORT_GENERIC      UINT64_C(0x10000)
// To improve test coverage, avoid optimizing plans
#define USORT_MINDLESS     UINT64_C(0x20000)
// Array is nearly sorted, even if not sorted on high bits
#define USORT_NEARLYSORTED UINT64_C(0x40000)
// Report when something odd happens, like replanning
#define USORT_VERBOSE      UINT64_C(0x80000)

// Flags that are meaningful in a task:
// uniform, bigpages,  (NOT: unstable, paremask)
// killuniques, ampletarget, compress, disjoint,
// distribute, fastadvice, fullyaligned, overlap,
// reverse, stable, (NOT: profile, strict)
// generic, mindless, nearlysorted, (NOT: verbose)
// fastcount
#define USORT_TASKFLAGS    UINT64_C(0x1000000076FF3)

// Meaningful flags that a tactic cannot ignore:
#define USORT_CRUCIALFLAGS (USORT_KILLUNIQUES | USORT_AMPLETARGET | USORT_COMPRESS | \
                            USORT_DISJOINT | USORT_DISTRIBUTE | USORT_OVERLAP | \
                            USORT_REVERSE | USORT_STABLE)

typedef struct usort_task {
  uint64_t flags;       // various boolean options: see above
  uint64_t n_items;     // maximum number of items to sort
  uint64_t x_items;     // expected number of items
  size_t   s_scratch;   // scratch space is this many bytes, plus
  uint16_t s_extra;     // this many bytes per item
  uint16_t s_item;      // size of each input item in bytes
  uint16_t s_output;    // size of each output item in bytes
  uint16_t m_align;     // alignment mask for source items
  int16_t  n_threads;   // # of threads to use
  int16_t  n_sorted;    // # of high bits already sorted on
  int16_t  n_counted;   // # of high bits for which counts are known
  int16_t  n_thumb;     // # of bits of thumb index to return
  int16_t  n_words;     // # of words in the mask: ceil(s_item/8)
  uint64_t mask[];      // mask to sort under
} usort_task_t;

// Meaning of s_scratch and s_extra:
// * If !(flags & USORT_DISJOINT), then source and target may be
//   identical, the target must be able to hold a properly aligned copy
//   of the source, and there is a disjoint scratch array of size
//       s_scratch + s_extra * (actual number of items).
// * Otherwise, source and target must not overlap, and there is a
//   scratch array of that size which is disjoint from both of them.
// In either case, the scratch array must be properly aligned for source
// items.  There is currently no way to indicate that the scratch space
// is adjacent to the source or target; this could change.

// Invariants:
// * !DISJOINT => !AMPLETARGET
// * DISJOINT && !COMPRESS => AMPLETARGET
// * COMPRESS <=> s_output < s_item
// * If n_thumb > 0 or n_counted > 0, then the most significant
//   MAX(n_thumb, n_counted) bits of mask[] are contiguous and lie
//   within a single word
// * If n_items == 0, then the entire task is zero; there is no work to do

PRIVATE size_t task_size(const usort_task_t* task);

PRIVATE usort_task_t* task_copy(const usort_task_t* task);

static inline size_t
scratch_size(const usort_task_t* task, int64_t n_items)
{ return task->s_scratch + n_items * task->s_extra; }

static inline size_t
scratch_size_max(const usort_task_t* task)
{ return scratch_size(task, task->n_items); }

// Enforce the invariants on flags mentioned above.  Also
// compute and store task->m_align.
PRIVATE void task_normalize_flags(usort_task_t* task);

// Check whether the task requires enough space for out-of-place
// operation.  (This depends on the set of available tactics.)
PRIVATE bool task_need_ample(const usort_task_t* task);

// Determine whether the target pointer needs to be realigned to handle
// source items.
PRIVATE bool task_must_realign(const usort_task_t* task);

// Impose the task option USORT_DISJOINT iff 'disjoint',
// impose USORT_AMPLETARGET iff 'disjoint' && (!USORT_COMPRESS || ample),
// impose USORT_OVERLAP iff 'overlap' && !'disjoint'.
PRIVATE void
task_set_motion(usort_task_t* task,
                bool disjoint,
                bool ample,
                bool overlap);

PRIVATE void
task_print(printer_f* printer,
           void* stream,
           const usort_task_t* task,
           int verbosity,
           int indent);

// Compute the proper alignment for items of the given size,
// where lax = !(task->flags & USORT_FULLYALIGNED).
static inline size_t
proper_alignment(size_t s_item, bool lax)
{ s_item |= (lax << 3); return s_item & -s_item; }

static inline void*
task_realign(const usort_task_t* task, void* target)
{ return (void*) (((intptr_t)target + task->m_align) &~ task->m_align); }


/*** BASIC STRUCTURES ***/

// A structure that locates a bitfield within an item
typedef struct usort_bitfield {
  int span;  // number of bits in the field
  int low;   // position of least significant bit:
             // low & 63 = position of bit within word (0 = lsb)
             // low >> 6 = index of word containing the field
} usort_bitfield_t;

// A structure that locates a mask for splitting on
typedef struct usort_splitfield {
  int power;      // splitters will produce 2^power fragments
  int word;       // which word of each item contains the mask
  uint64_t mask;  // a copy of that mask word for convenience
} usort_splitfield_t;

// An enumeration that describes where intermediate data lives
typedef enum location_e {
  loc_SOURCE = 0, loc_TARGET, loc_WORK, loc_LIMIT
} location_t;


/*** CODELETS ***/

// NOTE: A codelet operates either on a mask or on an interval of bits
// within some word of each item.  Historically this has always been the
// leading word.  Now the word in question may vary, but is determined
// by high bits in the interval specification, so that generic codelets
// can be written.  The item size and the reversal flag are usually built
// in also.

// The functions declared below choose an appropriate codelet for a
// task.  They accept a task structure and possibly other parameters
// specific to the type of codelet.  Usually they also accept a
// bitfield, but in most cases the field is only used to determine which
// word contains the relevant portion of the key.
//
// If task->flags includes USORT_GENERIC, the chooser should ignore
// everything and return the best generic codelet for the platform:
// one that works for arbitrary parameters.

static inline ssize_t
codelet_info(const usort_task_t* task)
{ ssize_t s = task->s_item; return (task->flags & USORT_REVERSE) ? -s : s; }

// *** count_bitfield_f: Set counts[i], for 0 <= i < (1<<r), to be the
// number of items in the given n-long array of s-byte items such that
// bits in the given bitfield have the value i.
typedef void
count_bitfield_f(int64_t n, void* array, usort_bitfield_t field,
                 uint64_t* restrict counts, size_t s);
count_bitfield_f*
usort_codelet_count_bitfield(const usort_task_t* task, usort_bitfield_t field);

// *** thumb_index_f: Fill in the portion of the thumb index from
// thumb[first] to thumb[last] inclusive by scanning the source array
// and examining bits low:low+span-1 in each entry.
typedef void
build_index_f(int64_t n, void* source, usort_bitfield_t field,
              uint64_t first, uint64_t last, uint64_t* restrict thumb, ssize_t s);
build_index_f*
usort_codelet_build_index(const usort_task_t* task, usort_bitfield_t field);

// *** near_sort_f: Sort the n-long array of s-byte items stably
// under the given mask, assuming that every item is close to its final
// position.  The target array may overlap the source array, but if so,
// its address must be lower.  The expected algorithm is insertion sort.
typedef void
near_sort_f(int64_t n, void* source, void* target,
            const uint64_t mask[], ssize_t s);
near_sort_f*
usort_codelet_near_sort(const usort_task_t* task, const uint64_t mask[]);

// *** inplace_bipartition_f: Partition the n-long array of s-byte items
// in place according to bit q=(bit&63) in word w=(bit>>6).  For a codelet
// that does reverse sorting, the items with bit 1 move to the start of
// the array; otherwise they move to the end.  Not stable.  Returns the
// number of elements in the low part of the array.
typedef int64_t
inplace_bipartition_f(int64_t n, void* array, uint64_t bit, ssize_t s);
inplace_bipartition_f*
usort_codelet_inplace_bipartition(const usort_task_t* task, usort_bitfield_t bitfield);

// *** radix_exchange_f: Sort the n-long array of s-byte items in place
// according to the bits under the mask run<<q, where q=(low&63), in
// word w=(low>>6), given that 'run' has the form (1<<r)-1 and the
// counts c[0:run] have been computed.  (The sum of the counts is the
// length of the array.)
typedef void
radix_exchange_f(const uint64_t counts[], void* array, usort_bitfield_t field,
                 ssize_t s);
radix_exchange_f*
usort_codelet_radix_exchange(const usort_task_t* task, usort_bitfield_t field);

// *** radix_pass_f: Sort the s-byte items source[0:n-1] stably on bit
// positions q:q+r-1 into the bins pointed to by target[0:(1<<r)-1].
// As usual, q=low&63 and the word index is low>>6.  May expand items
// from s bytes to 8*ceil(s/8) bytes.  The target pointers may be
// altered.  No overflow checking is done.
typedef void
radix_pass_f(int64_t n, void* source, void** targets,
             usort_bitfield_t field, size_t s);
radix_pass_f* 
usort_codelet_radix_pass(const usort_task_t* task, usort_bitfield_t field,
                         bool expand);

// *** radix_pass_and_count_f: Same as radix_pass_f, but also count the
// items on the bitfield specified by newlow and newspan and store the counts in
// counts[0:(1<<newspan)-1].  The two bitfields must reside within the same word.
typedef void
radix_pass_and_count_f(int64_t n, void* source, void** targets,
                       usort_bitfield_t field, usort_bitfield_t newfield,
                       uint64_t counts[], size_t s);
radix_pass_and_count_f*
usort_codelet_radix_pass_and_count(const usort_task_t* task, usort_bitfield_t field,
                                   bool expand);

// *** radix_pass_countless_f: Sort |s|-byte items stably from 1<<q
// buckets into 1<<r buckets, using bits f:f+r-1 of word low>>6 where
// f=low&63.  If any write to a target bucket crosses a barrier b0 or
// b1, abort and return 1; otherwise return 0.  On successful return,
// target[i] must point just beyond the data stored in the ith
// target pocket.  The caller is responsible for keeping a copy of the
// original target pointers and checking for bucket overflow.
typedef int
radix_pass_countless_f(int64_t q, usort_bitfield_t field,
                       void** source, void** targets, void* b0, void* b1,
                       ssize_t s);
radix_pass_countless_f*
usort_codelet_radix_pass_countless(const usort_task_t* task, usort_bitfield_t field,
                                   bool expand);

// *** cull_uniques_f: Remove items with unmatched keys via single-bit
// hashing, reading from source[0:n-1] and writing to target[0:n-1].
// The source and target may be identical or disjoint, or the target may
// overlap the start of the source.  The scratch[] array must hold n>>1
// 32-bit values.  Assumes the hash table ht[0:(2^span)-1] has been
// cleared.
typedef int64_t
cull_uniques_f(int64_t n, usort_bitfield_t field,
               void* source, uint64_t* restrict ht, 
               uint32_t* restrict scratch, void* target,
               size_t s);
cull_uniques_f*
usort_codelet_cull_uniques(const usort_task_t* task, usort_bitfield_t field);

// *** shuffle_bits_f: Rearrange the bits in each item according to the
// given permutation.  Specifically, bit i in the output comes from bit
// perm[i] in the input.  [This function is not yet defined or used.]
typedef void
shuffle_bits_f(int64_t n, void* source, uint32_t perm[], size_t s);
shuffle_bits_f*
usort_codelet_shuffle_bits(const usort_task_t* task, bool centrifuge);

// *** compare_mask_f: Unset all the bits in the given mask on which
// all source items agree with the model.
typedef void
compare_mask_f(int64_t n, void* source, void* model, uint64_t mask[], size_t s);
compare_mask_f*
usort_codelet_compare_mask(const usort_task_t* task);

// *** trim_bytes_f: Remove the top s_head bytes from each source item,
// where 0 < s_head <= 8, and optionally remove the last s_tail bytes,
// where s_tail + s_head + s_output = 0 mod 8 and 0 <= s_tail < 8.
// The input items have size s_head + s_output + (curtail ? s_tail : 0) and
// must be properly aligned for this size.  Pack the remaining s_output bytes
// into the target array.
typedef void
trim_bytes_f(int64_t n, size_t s_head, void* source, void* target, size_t s_output);
trim_bytes_f*
usort_codelet_trim_bytes(const usort_task_t* task, size_t s_head, bool curtail);

// Packing/unpacking codelets are special because they involve several
// functions, so we package them up as objects.  The packing codelets
// return a pointer to the spot just beyond the last item packed.
typedef struct usort_packer {
  void* (*pack)(int64_t n, void* source, void* target, size_t s_item);
  void* (*pack_aligned)(int64_t n, void* source, void* target, size_t s_item);
  void (*unpack)(int64_t n, void* source, void* target, size_t s_item);
  void (*unpack_aligned)(int64_t n, void* source, void* target, size_t s_item);
} usort_packer_t;

const usort_packer_t*
usort_codelet_packer(uint64_t flags, int64_t n_items, size_t s_item);


// CODELETS FOR SPLITTING NON-UNIFORM DATA

// *** sample_splitfield_f: Take a random sample of size 2^(power+excess)
// of the keys under the given splitfield.
typedef void
sample_splitfield_f(int64_t n, void* array, usort_splitfield_t field,
                    int excess, brand_t* prng, uint64_t* restrict sample, size_t s);
sample_splitfield_f*
usort_codelet_sample_splitfield(const usort_task_t* task, usort_splitfield_t split);

// *** count_splitfield_f: Set counts[i], for 0 <= i < (1<<power), to be
// the number of items in the given n-long array of s-byte items such that
// splitters[i] <= (item[word] & mask) < splitters[i+1], where
// splitters[0] is treated as 0 and splitters[1<<power] is treated as
// infinite (neither of these values is accessed).
typedef void
count_splitfield_f(int64_t n, void* array, usort_splitfield_t field,
                   const uint64_t* splitters, uint64_t* restrict counts, size_t s);
count_splitfield_f*
usort_codelet_count_splitfield(const usort_task_t* task, usort_splitfield_t split);

// *** splitter_exchange_f: Same as radix_exchange_f, but sorts each item
// into bin i where splitters[i] <= (item[word] & mask) < splitters[i+1].
typedef void
splitter_exchange_f(const uint64_t counts[], void* array,
                    usort_splitfield_t field, const uint64_t* splitters,
                    ssize_t s);
splitter_exchange_f*
usort_codelet_splitter_exchange(const usort_task_t* task, usort_splitfield_t split);

// *** splitter_pass_f: Same as radix_pass_f, but sorts each item into bin i
// where splitters[i] <= (item[word] & mask) < splitters[i+1].
typedef void
splitter_pass_f(int64_t n, void* source, void** targets,
                usort_splitfield_t field, const uint64_t* splitters, size_t s);
splitter_pass_f*
usort_codelet_splitter_pass(const usort_task_t* task, usort_splitfield_t split,
                            bool expand);



/*** GLOBAL SORTING CONTEXTS ***/

typedef struct usort_plan usort_plan_t;

typedef struct usort_sorter {
  int trace;           // trace execution above this depth
  uint64_t options;    // all the options
  size_t s_align[3];   // alignment for loc_SOURCE, loc_TARGET, loc_WORK
  compare_mask_f* comparer;  // for paremask
  usort_plan_t* plan;  // sorting plan
} usort_sorter_t;

// Create an empty sorter
PRIVATE usort_sorter_t* sorter_create(void);

// Set the maximum alignment for each memory area
PRIVATE void sorter_set_align(usort_sorter_t* sorter, const usort_task_t* task);

// Destroy a sorter and its plan(s)
PRIVATE void sorter_destroy(usort_sorter_t* sorter);

// Get a PRNG (brand) for the current thread (NULL return => out of memory).
// The sorter may influence the seed, but NULL is an acceptable argument.
brand_t* usort_get_prng(usort_sorter_t* sorter);

// Free PRNG allocations for the calling thread only
PRIVATE void prng_cleanup(void);


/*** TACTICS ***/

#define TACTIC_ARGS 4   // Maximum number of arguments for a tactic
struct usort_tactic {
  const char* name;     // An informal name for this tactic, for debugging
  int n_args;           // How many arguments does this tactic have?
  int n_sub;            // How many subproblems does this tactic produce?
  uint64_t understand;  // Bitmask: which crucial flags does this tactic understand?

  // Decide whether the tactic can be used.  If so, return NULL and
  // fill in the first n_args elements of args[] to be passed to the
  // 'configure' method.  Otherwise return an error string.
  const char* (*consider)(const usort_task_t* task,
                          int64_t args[]);

  // Build a parameter structure for this tactic, and fill in subtasks
  // (if not a leaf tactic).  A non-NULL return means that the arguments
  // were rejected.  For this to happen with arguments provided by
  // consider() is an error.  The caller must initialize *p_parms to
  // NULL, and on an error return, must free *p_parms if non-NULL.
  // A NULL return with *p_parms == NULL means that memory allocation
  // failed; the caller should check for this also.
  const char* (*configure)(const usort_task_t* task,   // input task
                           const int64_t args[],       // from consider()
                           void** p_parms,             // put parameter structure here
                           usort_task_t* subtasks[]);  // output task(s)

  // Execute the tactic, in a serial warp if n_threads > 1, and
  // otherwise on one thread without using loom.  If thumb is non-NULL,
  // thumb[0] is added to all returned thumb values.  Return value is the
  // number of items remaining, or a negative error code.
  int64_t (*execute)(usort_plan_t* plan,  // Yields task, parameters, etc.
                     int64_t n,           // Number of items to sort
                     void* source,        // Where to read them
                     void* target,        // Where to write them
                     void* work,          // Scratch space to use
                     const uint64_t* counts,
                     uint64_t* thumb);

  // Print a representation of the use of this tactic within a plan
  // (assuming plan->tactic is this tactic)
  void (*print)(printer_f* printer,    // Printing function (e.g., fprint)
                void* stream,          // Its first argument (e.g., file)
                usort_plan_t* plan);   // Determines task and parameters
};

// Parameter structures for existing tactics are all flat structures
// (possibly including flexible arrays), so they can be released with a
// call to free().  A tactic with no parameters can declare and return
// this value from configure(): PRIVATE const void* usort_noparameters;

// Parallel/serial tactics
PRIVATE const usort_tactic_t
  usort_tactic_Almost,         // Sort on some high bits, then finish
  usort_tactic_Centrifuge,     // Unshuffle bits (in place), sort, reshuffle
  usort_tactic_Sessile_Partition,
  usort_tactic_Mobile_Partition,
  usort_tactic_Sessile_Split,
  usort_tactic_Mobile_Split,
  usort_tactic_Precount,       // Count some high bits, then sort
  usort_tactic_Presort;        // Sort on low bits, then stably on high bits

// Serial-only tactics
PRIVATE const usort_tactic_t
  usort_tactic_nosort,
  usort_tactic_uniform,
  usort_tactic_nonuniform,
  usort_tactic_killsort,
  usort_tactic_nearsort;

// An enum for future use: only RETRY_NONUNIFORM is currently needed.
enum usort_retry_e {
  RETRY_FEWERTHREADS = -100,
  RETRY_MOREITEMS = -101,
  RETRY_NONUNIFORM = -102,
};


/*** PLANS ***/

// In the current design, plans are very simple: just a tree of tactics
// (often just a linked list).  Most of the complexity is in the
// individual tactic parameter structures.

#define PLAN_SUBPLANS 4
struct usort_plan {
  usort_sorter_t* sorter;         // link to global context
  int depth;                      // 0 = top level, 1 = first-level subplans, etc.
#if ENABLE_PROFILING
  int number;                     // index in preorder traversal
  const char* name;               // name for this node
#endif
  const usort_task_t* task;       // Task that this plan performs
  const usort_tactic_t* tactic;   // Tactic to apply
  void* parameters;               // Parameters for the tactic
  // Subplans are not necessarily constant, because someday we might
  // want to fill in fallback plans as we find them
  usort_plan_t* subplans[PLAN_SUBPLANS];  // Zero or more subplans
};

// The following planning functions guarantee to find a plan if the sort
// is unstable, or the DISJOINT and AMPLETARGET flags are set, or the
// scratch space is at least as large as the source array.

// Quickly make a plan for the given task and place it in *p_plan.  The
// plan will include the task itself, not a copy of it.  The task may be
// altered for efficiency without changing its function, for instance by
// setting the number of threads to 1.  The depth argument should be zero.
// Negative return values are error codes; positive return values
// indicate success.  The meaning carried by a positive return value is
// reserved for future use.
PRIVATE int64_t
plan_create_standard(usort_sorter_t* sorter,
                     usort_task_t* task,
                     usort_plan_t** p_plan,
                     int depth,
                     int verbosity);

// Find a good plan for the given task (or quickly find a plan, if
// task->flags & USORT_FASTADVICE) while minimizing task->scratch.
PRIVATE int64_t
plan_optimize(usort_sorter_t* sorter,
              usort_task_t* task,
              usort_plan_t** p_plan);

PRIVATE void
plan_print(printer_f* printer,
           void* stream,
           usort_plan_t* plan,
           int verbosity,
           int indent);

// This function is exposed but not intended for public use
void
usort_print_plan(FILE* stream,
                 usort_plan_t* plan,
                 int verbosity);

// Destroy the plan and the associated task
PRIVATE void
plan_destroy(usort_plan_t* plan);

#if ENABLE_PROFILING
PRIVATE int
plan_prepare_timers(usort_plan_t* plan, int label);
#endif



/*** EXECUTION ***/

// Under normal circumstances, usort_execute() simply transfers control
// to plan->tactic->execute(), but when testing/debugging it does more.
// It may also be able to handle the case of a missing plan.  This function
// can be called by any thread if plan->task->n_threads==1, and otherwise
// must be called in a serial warp.
PRIVATE int64_t
usort_execute(usort_plan_t* plan,
              int64_t n,
              void* source,
              void* target,
              void* work,
              const uint64_t* counts,
              uint64_t* thumb);

// Perform subsorts, 2^span of them, one after another, and finish the
// thumb index except for its final entry.  The number of items in the
// ith subarray (0 <= i < 2^span) is lengths[i].  If plan->subplans[1]
// is non-NULL and this subplan performs disjoint sorting while
// plan->subplans[0] assumes overlap, then plan->subplans[1] is used
// whenever possible.  Otherwise we use plan->subplans[0], which must be
// non-NULL.  We assume that partitioning was done on the top 'span' bits.
//
// A nonnegative return value is the total number of items in the
// output; a negative return value is an error code.
PRIVATE int64_t
sequential_subsorts(usort_plan_t* plan,
                    int64_t span,
                    const uint64_t lengths[],
                    void* source,
                    void* target,
                    void* work,
                    const uint64_t counts[],
                    uint64_t thumb[]);

// Same as sequential_subsorts(), but the plan used to sort the
// ith subarray is plan->subplans[1+special[i]], there is no count
// array or thumb index, and the subsorts cannot compress or cull.
PRIVATE int64_t
sequential_splitsorts(usort_plan_t* plan,
                      int64_t power,
                      const bool special[],
                      const uint64_t lengths[],
                      void* source,
                      void* target,
                      void* work);

// Perform subsorts, 2^span of them, by enqueuing internal loom tasks
// and executing them via 'subplan', which must not be NULL.  If
// 'by_thread' is true, scratch space is partitioned equally among
// threads; otherwise it is partitioned by subsort.  If any subsort has
// too many items, it is performed separately, in parallel if possible,
// using a temporary plan.  Once the subsorts are done, if packplan !=
// NULL, the results are packed in parallel into the 'final' array; the
// final and target arrays must not overlap in this case.  If counts !=
// NULL or thumb != NULL, we assume that partitioning was done on the
// top 'span' bits.
//
// A nonnegative return value is the total number of items remaining; a
// negative return value is an error code.
PRIVATE int64_t
concurrent_subsorts(usort_plan_t* plan,
                    usort_plan_t* subplan,
                    int64_t span,
                    const uint64_t lengths[],
                    bool by_thread,
                    size_t s_work,
                    void* source,
                    void* target,
                    void* work,
                    const uint64_t counts[],
                    uint64_t thumb[],
                    usort_plan_t* packplan,
                    void* final);

// Same as concurrent_subsorts(), but the plan used to sort the
// ith subarray is plan->subplans[1+special[i]], there is no count
// array or thumb index, and the subsorts cannot compress or cull.
// We assume that the two subtasks are identical but for the mask.
PRIVATE int64_t
concurrent_splitsorts(usort_plan_t* plan,
                      int64_t power,
                      const bool special[],
                      const uint64_t lengths[],
                      bool by_thread,
                      size_t s_work,
                      void* source,
                      void* target,
                      void* work);

// Retrieve exclusive timings via actimer_get_data_total(), returning
// a bitmask of the valid timers (zero if profiling is disabled).
uint64_t
usort_get_profile(int64_t ticks[],
                  int64_t work[],
                  const char* names[]);


/*** COUNT OPERATIONS ***/

// Form output counts by summing contiguous blocks of 2^k input counts,
// where k = inspan - outspan > 0.
PRIVATE void
counts_consolidate(int inspan, const uint64_t input[],
                   int outspan, uint64_t output[]);

// Convert counts to a disjoint thumb index, provided that span >= n_thumb.
PRIVATE void
counts_to_thumb(int span, const uint64_t counts[], bool reverse,
                int n_thumb, uint64_t thumb[]);

// Very similar to counts_to_thumb, but multiplies the counts by s_item.
// Counts and pointers must be different.
PRIVATE void
counts_to_pointers(int span, const uint64_t* restrict counts,
                   size_t s_item, bool reverse, void* basis,
                   void** restrict pointers);

// Shrink a thumb index, possibly in place.
PRIVATE void
thumb_decimate(int inspan, uint64_t input[],
               int outspan, uint64_t output[]);

// Convert a thumb index to counts, possibly in place, provided that
// n_thumb >= span.  The array size is n rather than thumb[1<<n_thumb].
PRIVATE void
counts_from_thumb(int n_thumb, uint64_t thumb[], int64_t n,
                  bool reverse, int span, uint64_t counts[]);



/*** MASK OPERATIONS ***/

/* Analysis of an existing mask */

// Compute the number of words in the mask (to set task->n_words)
PRIVATE int mask_words(const usort_task_t* task);

// Return a bitfield describing the leading 'span' bits of the mask.
PRIVATE usort_bitfield_t mask_top_field(const usort_task_t* task, int span);

// Return a splitfield describing 2^power splitters on the leading word of the mask.
PRIVATE usort_splitfield_t mask_top_split(const usort_task_t* task, int power);

// Find the length of the leading run of 1's in the given word.
PRIVATE int word_initial_run(uint64_t m);

// Find the length of the leading run of 1's in the first nonzero word
// of the mask.
PRIVATE int mask_initial_run(const usort_task_t* task);

// Compute the total density of the mask.
PRIVATE int mask_density(const usort_task_t* task);

// Count the total number of runs in all w words of the mask.
PRIVATE int mask_runs(int w, const uint64_t mask[]);

// Count the number of runs of 1's in a single word.
PRIVATE int word_runs(uint64_t m);

// Count the number of all-zero words in the mask that come before
// the last non-zero word.
PRIVATE int mask_gaps(int w, const uint64_t mask[]);

// Compute the number of bytes trimmed off by compressed sorting,
// using task->mask and task->n_thumb (and endianness).
PRIVATE int mask_trim_bytes(const usort_task_t* task);

// Find the first nonzero word in the mask
PRIVATE int mask_first_word(const usort_task_t* task);

// Find the last nonzero word in the mask
PRIVATE int mask_last_word(const usort_task_t* task);

/* Modification of a mask */

// Zero out all but the most significant n bits of the w-word mask.
PRIVATE void mask_truncate(int n, int w, uint64_t mask[]);



/*** PLATFORM-SPECIFIC FUNCTIONS ***/

PRIVATE void usort_cpu_init(void);

PRIVATE int usort_preferred_power(const usort_task_t* task, bool inplace);

PRIVATE size_t usort_words_per_line(void);

// Size per thread of the largest cache
size_t usort_cache_per_core(void);

// Size per thread of the fastest cache
PRIVATE size_t usort_fast_cache_bytes(void);

// Size per thread of the largest cache that is private to a core
PRIVATE size_t usort_private_cache_bytes(void);



/*** FUNCTIONS TO SUPPORT TESTING ***/

// Someday, all these functions should be multithread-enabled.

// Fill the (s_total)-byte array with random data using brand().  The
// array need not have any particular alignment.  If prng is NULL,
// a generator will be obtained from usort_get_prng(NULL).
void usort_scribble(size_t s_total, void* array, brand_t* prng, bool bias);

// Compute a checksum that is invariant under permutations.  The array
// must be aligned to a multiple of the largest power of 2 dividing
// (s_item | 8).  If s_head > 0, the top s_head bytes of each item are
// removed before computing the checksum.
uint64_t usort_checksum(size_t s_item, int64_t n_items, void* array,
                        size_t s_head);

// Test whether an array is sorted under a mask.  Returns 0 on success,
// otherwise the minimum i such that array[i-1] and array[i] are out
// of order.
int64_t usort_unsorted(size_t s_item, int64_t n_items, void* array,
                       const uint64_t mask[], bool reverse);

// Check whether the thumb index is consistent with a sorted array
// (assuming the array is correctly sorted).  Return value of 0 means
// yes, rv<0 is an error code, rv>0 means thumb[rv] is wrong.
int64_t usort_check_index(int n_thumb, int n_valid, uint64_t thumb[],
                          size_t s_item, int64_t n_items, void* array,
                          const uint64_t mask[], bool reverse);

void usort_shift_slowly(int64_t n, size_t s_item, size_t s_head, uint64_t* array);

void usort_array_print(size_t s_item, int64_t n_items, void* array);



/*** UTILITY FUNCTIONS ***/

static inline bool
usort_properly_aligned(void* p, size_t s)
{ return (7 & s-1 & ~s & (intptr_t)p) == 0; }

// Function to test whether an array of m bytes overlaps an array of n bytes
static inline bool
usort_overlap(int64_t m, void* p, int64_t n, void* q)
{ return !((char*)q + n <= (char*)p || (char*)p + m <= (char*)q); }

// Align a pointer to a given power of two
static inline void*
usort_align(void* ptr, size_t s_align)
{ return (void*) ((intptr_t)ptr + (s_align - 1) &~ (s_align - 1)); }

static inline void*
usort_align64(uint64_t* ptr, int64_t words)
{ return (void*) ((intptr_t)(ptr + words - 1) &~ (sizeof(uint64_t)*words - 1)); }

// usort_oversqrt(n) computes a slight overestimate of the floor of the
// square root of n, using only integer arithmetic and bit counting.
static inline uint64_t
usort_oversqrt(uint64_t n) {
  uint64_t k = 64 - _leadz(n);      // 2^(k-1) <= n < 2^k
  uint64_t t = UINT64_C(1) << k/2;  // initial estimate, within factor of sqrt(2)
  t = (t + (n >> k/2) + 1) / 2;     // overestimate, within a factor of 3/sqrt(8)
  // One more iteration would get within a factor of 17/sqrt(288) < 1.00174,
  // but that would require integer division, which could be slow
  return t;
}

PRIVATE int
fprintf_adapter(void* stream, const char* format, ...);


#endif // ndef USORT_PRIVATE_H
