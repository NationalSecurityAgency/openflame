// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Tactic "uniform" performs stable out-of-place sorting of
// uniform data in the traditional usort way: radix sorting on roughly
// lg(n) bits of key without counting (falling back to nonuniform
// sorting on overflow) and finishing up with an insertion sort.


#include <assert.h>
#include <string.h>
#include "private.h"


/*** PARAMETERS AND THEIR CONSTRUCTION ***/

typedef struct uniform_parms {
  // Parameters that describe the passes:
  usort_bitfield_t field;  // field we are sorting on
  int power;           // lg(main radix)
  int n_passes;        // total number of passes
  int n_full;          // number of passes at power (rest are at power-1)
  bool expand;         // does the first pass expand the items?
  bool polish;         // is a final insertion sort required?
  bool finish;         // or must we compress and possibly index?
  location_t where;    // where does the data end up after repacking?

  // Parameters that describe the buckets:
  size_t s_overhead;   // bucket size is this size...
  size_t s_unit;       // plus a multiple of this unit...
  int64_t scale;       // namely, (n_items >> scale) times that unit
  size_t s_padding;    // bucket size includes this much padding
  size_t s_srcalign;   // extra space needed to align source buckets
  size_t s_wrkalign;   // extra space needed to align scratch buckets

  // Codelets, etc.
  radix_pass_countless_f* starter;
  radix_pass_countless_f* worker;
  near_sort_f* polisher;
  divbymul_t reciprocal;    // for deriving bucket counts from bucket sizes
  build_index_f* indexer;
  usort_bitfield_t xfield;
  trim_bytes_f* trimmer;    // use this if beheading
  const usort_packer_t* packer;   // use this if only curtailing
} uniform_parms_t;

static inline size_t
bucket_size(const uniform_parms_t* parms, int64_t n_items)
{
  return parms->s_overhead + parms->s_unit * (n_items >> parms->scale);
}

static void
prepare_sizes(const usort_task_t* task, uniform_parms_t* parms,
              int64_t n_items, int power)
{
  const size_t s_line = usort_words_per_line() << 3;
  size_t s_item = 8 * task->n_words;

  // In this function, a "unit" is the least common multiple of the
  // item size and the cache line size.
  int shift = _trailz(s_line) - _trailz(s_item | s_line);
  size_t s_unit = s_item << shift;

  // Compute the constant term in the formula for bucket size.  We allow
  // for five standard deviations of variation, and use the inequality
  //     ceil((x + y)/unit) - floor(x/unit) <= floor(y/unit) + 2
  // with x = (n/radix)*s_item and y = fivesigma*s_item.
  // We also allow for at least one cache line of padding in each bucket.
  // (OPTME: only if prestashing?)
  int64_t fivesigma = usort_oversqrt((25 * n_items) >> power);
  int64_t n_padding = (s_line + s_item - 1) / s_item;
  int64_t n_units = ((fivesigma + n_padding) >> shift) + 2;
  // Padding must be at least one cache line, and must be a multiple
  // of the item size so that pointers can be compared for equality.
  parms->s_padding = n_padding * s_item;

  // If the unit is a power of two, we want the bucket size to be an odd
  // number of units, so as to stagger buckets in the cache.
  int64_t make_odd = !(s_item & s_item-1);
  // In this case, the effective unit size is doubled, so we must
  // reevaluate n_units and then make it odd.  The overall effect is:
  n_units = (n_units + 2*make_odd) | make_odd;
  parms->s_overhead = n_units * s_unit;
  parms->s_unit = s_unit << make_odd;
  parms->scale = power + shift + make_odd;

  // We may need some padding at the beginning of the source array to
  // ensure that when repacking items into the array, no item partially
  // overlaps its destination.  The term s_item is for padding; the term
  // (s_line - s_align) is for cache alignment.
  size_t s_temp = s_item | (task->flags & USORT_FULLYALIGNED ? s_line : (size_t)8);
  size_t s_align = s_temp &~ -s_temp;
  parms->s_srcalign = s_item + (s_line - s_align);
  parms->s_wrkalign = s_line - s_align;
}

// Compute the excess scratch space beyond n * s_item bytes needed to
// sort n items, assuming n <= task->n_items and realizing that the
// number of buckets in the source array will vary with n.
static size_t
excess_scratch(const usort_task_t* task, const uniform_parms_t* parms)
{
  if (parms->n_passes <= 1)
    return parms->s_wrkalign + (parms->s_overhead << parms->power);
  else {
    size_t s_linear = (8 * task->n_words) * task->n_items;
    return (s_linear >> parms->power-1) + parms->s_srcalign + parms->s_wrkalign
      + (2 * parms->s_overhead << parms->power) + (2 * parms->s_overhead)
      + (-task->s_item & 7) * task->n_items;
    // The final term accounts for the loss of room for expanded buckets
    // in a packed source array
  }
}

static const char* 
make_uniform_parms(const usort_task_t* task, int run, uniform_parms_t* parms)
{
  // Decide how many bits we wish to sort on before tidying up
  int span = MAX(1, 63 - _leadz(task->n_items));
  int bits = mask_density(task);
  if (span > run) {
    if (run < bits)
      return "relevant part of the mask has a gap";
    span = run;
  }

  // Divide the task into passes and adjust the radix
  int power = usort_preferred_power(task, false);
  int n_passes = (span + power - 1) / power;
  span = power * n_passes;
  if (span > run) {
    power = (run + n_passes - 1) / n_passes;
    span = run;
  }

  // Store the parameters that describe the passes
  parms->field = mask_top_field(task, span);
  parms->power = power;
  parms->n_passes = n_passes;
  parms->n_full = 1 + ((span - 1) % n_passes);
  parms->polish = (span < bits);
  
  prepare_sizes(task, parms, task->n_items, power);
  return NULL;
}


/*** TACTIC METHODS ***/

static const char*
uniform_consider(const usort_task_t* task, int64_t args[])
{
  if (task->n_threads > 1)
    return "too many threads";
  int run = mask_initial_run(task);
  if (task->n_thumb > run)
    return "too many thumb bits";
  if (task->s_item <= 1)
    return "items are too small";

  // Nothing to do but try to construct parameters
  uniform_parms_t localparms;
  const char* error = make_uniform_parms(task, run, &localparms);
  if (error)
    return error;
  size_t s_item = 8 * task->n_words;
  size_t s_need = excess_scratch(task, &localparms);
  // We require (s_need + n * s_item) <= scratch_size(task, n)
  // for all n between 0 and n_items inclusive.
  if (s_need > task->s_scratch ||
      s_need + task->n_items * s_item > scratch_size_max(task))
    return "insufficient scratch space";

  // Encapsulate the parameters in a tactic argument
  uniform_parms_t* parms = calloc(1, sizeof(uniform_parms_t));
  if (parms == NULL)
    return "out of memory";
  *parms = localparms;
  args[0] = (int64_t) parms;
  return NULL;
}

static const char*
uniform_configure(const usort_task_t* task, const int64_t args[],
                  void** p_parms, usort_task_t* subtasks[])
{
  uniform_parms_t* parms = (uniform_parms_t*) args[0];
  *p_parms = parms;
  size_t s_head = task->s_item - task->s_output;

  usort_bitfield_t subfield = { .span = parms->power, .low = parms->field.low };
  parms->expand = (task->s_item & 7);
  parms->starter = usort_codelet_radix_pass_countless(task, subfield, parms->expand);

  if (parms->expand) {
    usort_task_t* newtask = task_copy(task);
    newtask->s_item = 8 * task->n_words;
    task_normalize_flags(newtask);
    task = newtask;
    parms->worker = usort_codelet_radix_pass_countless(task, subfield, false);
  }
  else
    parms->worker = parms->starter;
  _divbymul_prep(task->s_item, &parms->reciprocal);

  // What finishing operations must this tactic do by itself?
  int finalpower = parms->power - (parms->n_full < parms->n_passes);
  bool needindex = (task->n_thumb > task->n_counted) && (task->n_thumb > finalpower);
  bool compress = (task->flags & USORT_COMPRESS);
  parms->finish = parms->expand || (compress /* && !killall */ && !parms->polish);

  if (parms->polish)
    parms->polisher = usort_codelet_near_sort(task, task->mask);
  if (parms->finish) {
    if (needindex) {
      int finalpower = parms->power - (parms->n_full < parms->n_passes);
      parms->xfield.span = task->n_thumb - finalpower;
      parms->xfield.low = parms->field.low + parms->field.span - task->n_thumb;
      parms->indexer = usort_codelet_build_index(task, parms->xfield);
    }
    if (s_head > 0)
      parms->trimmer = usort_codelet_trim_bytes(task, s_head, parms->expand);
    else
      parms->packer = usort_codelet_packer(task->flags & USORT_GENERIC,
                                           task->x_items, task->s_output);
  }

  // Under certain conditions, we create a subtask to complete the work.
  if (!parms->finish && (task->n_thumb > 0 || compress /* || killall */)) {
    // We will have packed buckets into target, with the following exception.
    bool stuck = (task->flags & USORT_DISJOINT) && !(task->flags & USORT_AMPLETARGET);
    parms->where = stuck ? loc_SOURCE : loc_TARGET;
    usort_task_t* subtask = subtasks[0];
    memcpy(subtask, task, task_size(task));
    subtask->n_sorted = parms->field.span;
    subtask->n_counted = MAX(finalpower, task->n_counted);
    task_set_motion(subtask, stuck, false, task_must_realign(task));
    subtask->s_scratch = 0;
    subtask->s_extra = 0;
  }
  else
    parms->where = loc_TARGET;

  if (parms->expand)
    free((void*)task);
  return NULL;
}

/* The main subroutine: sorts from 2^s buckets to 2^t buckets according
 * to bit positions low:low+t-1.  The ith source bucket begins at
 * sources[i] and ends just before sources[i+2^s].  The jth destination
 * bucket begins at targets[j] and has usable size s_bucket (in bytes),
 * which excludes padding.  Buckets must be cache-aligned.
 * There can be at most one gap in the sequence of buckets, and the
 * ends of the last buckets in the contiguous runs, exclusive of padding,
 * must be stored in targets[-1] and/or targets[-2].
 *
 * Returns true if successful and false if some bucket overflowed.  Upon
 * a successful return, target[j+2^t] points just beyond the data
 * stored in the jth bucket.
 */
static bool
scatter(const uniform_parms_t* parms, bool expanded,
        int64_t s, void** sources, int64_t t, void** targets,
        int64_t low, size_t s_bucket, ssize_t info)
{
  int64_t n_buckets = INT64_C(1) << t;

  // Set up bucket pointers and call the codelet
  void** levels = targets + n_buckets;
  memcpy(levels, targets, sizeof(void*) << t);
  usort_bitfield_t field = { .low = low, .span = t };
  radix_pass_countless_f* worker = expanded ? parms->worker : parms->starter;
  if (worker(s, field, sources, levels, targets[-2], targets[-1], info))
    return false;

  // Check for overflow
  bool ok = true;
  for (int64_t j = 0; j < n_buckets; j++)
    ok &= (levels[j] <= targets[j] + (s_bucket - parms->s_padding));
  return ok;
}

static void
repack_buckets(int64_t n_buckets, int64_t flip, void** sources, void* target)
{
  for (int64_t i = 0; i < n_buckets; i++) {
    int64_t j = i ^ flip;
    size_t s_content = (char*)sources[j+n_buckets] - (char*)sources[j];
    memmove(target, sources[j], s_content);
    target = (char*)target + s_content;
  }
}

static int64_t
uniform_execute(usort_plan_t* plan, int64_t n, void* source, void* target, void* work,
                const uint64_t* counts, uint64_t* thumb)
{
  const size_t s_line = usort_words_per_line() << 3;
  const usort_task_t* task = plan->task;
  const uniform_parms_t* parms = plan->parameters;
  int64_t power = parms->power;
  void *pointers[(4 << power) + 4];
  void **sources, **targets, **temp;
  char *p, *q, *top;
  int64_t i, phase, low, phases, n_buckets;
  bool shrink;
  
  // STEP 0: Setup, with cache alignment and padding
  int64_t flip = (task->flags & USORT_REVERSE) ? _maskr(power) : 0;
  ssize_t info = codelet_info(task);
  size_t s_bucket = bucket_size(parms, n);
  sources = pointers + 2;
  targets = pointers + (2 << power) + 4;
  p = usort_align(work, s_line);
  top = (char*)source + n * task->s_item;

  // STEP 1: Perform the first sort into 2^power buckets
  sources[0] = source;
  sources[1] = top;
  for (i = 0; i < (1 << power); i++, p += s_bucket)
    targets[i ^ flip] = p;
  targets[-1] = NULL;
  targets[-2] = p - parms->s_padding;
  phase = 0;
  low = parms->field.low;
  if (!scatter(parms, false, 0, sources, power, targets, low, s_bucket, info))
    goto salvage;
  phase = 1, low += power, SWAP(sources,targets,temp);

  // Adjust the codelet info for future codelets
  if (parms->expand)
    info = (task->flags & USORT_REVERSE) ? -8 * task->n_words : 8 * task->n_words;

  // STEP 2: Repeatedly sort from 2^power buckets to 2^power buckets
  phases = parms->n_passes;
  if (phase < phases) {
    q = usort_align((char*)source + 8 * task->n_words, s_line);
    for (i = 0; q + 2*s_bucket <= top; i += 2, q += 2*s_bucket)
      targets[i ^ flip] = q, targets[i+1 ^ flip] = q + s_bucket;
    for (; i < (1 << power); i++, p += s_bucket)
      targets[i ^ flip] = p;
    targets[-1] = q - parms->s_padding;
    targets[-2] = p - parms->s_padding;
    assert(p <= (char*)work + scratch_size(task, n));
    for (; phase < parms->n_full; phase++, low += power, SWAP(sources,targets,temp))
      if (!scatter(parms, true, power, sources, power, targets, low, s_bucket, info))
        goto salvage;
  }

  // STEP 3: Sort from 2^power buckets to 2^(power-1) buckets
  if (phase < phases) {
    // Join up buckets in pairs; they remain composed of units
    for (i = 0; i < (1 << power-1); i++)
      targets[i] = targets[2*i + (flip & 1)];
    // Equivalently: targets[i ^ (flip>>1)] <- targets[2*i ^ flip]
    s_bucket *= 2;
    if (!scatter(parms, true, power, sources, power-1, targets, low, s_bucket, info))
      goto salvage;
    phase++, low += power-1, SWAP(sources,targets,temp);
  }

  // STEP 4: Repeatedly sort from 2^(power-1) buckets to 2^(power-1) buckets
  if (phase < phases) {
    for (i = 0; i < (1 << power-1); i++)
      targets[i] = targets[2*i + (flip & 1)];
    for (; phase < phases; phase++, low += power-1, SWAP(sources,targets,temp))
      if (!scatter(parms, true, power-1, sources, power-1, targets, low, s_bucket, info))
        goto salvage;
  }

  // STEP 5: Get counts of final buckets if we need them.  Starting here,
  // we redefine 'power' to be the power of the final pass.
  shrink = (parms->n_full < phases);
  power -= shrink;
  n_buckets = INT64_C(1) << power;
  uint64_t* localcounts = (uint64_t*) targets;
  bool morecounts = (power > task->n_counted);
  if (parms->polish || parms->finish || (plan->subplans[0] && morecounts))
    for (i = 0; i < n_buckets; i++) {
      size_t s_local = (char*)sources[i+n_buckets] - (char*)sources[i];
      localcounts[i] = _divbymul63(s_local, parms->reciprocal);
    }

  // STEP 6: Pack buckets into an array, the target array if possible,
  // via nearsort or compression (perhaps indexing first) or mere copying.
  void* intermed = (parms->where == loc_SOURCE) ? source : task_realign(task, target);
  if (parms->polish) {
    if (parms->expand) {
      // Due to expansion, we must nearsort in place
      for (i = 0; i < n_buckets; i++) {
        int64_t j = i ^ (flip >> shrink);
        parms->polisher(localcounts[j], sources[j], sources[j], task->mask, info);
      }
    }
    else {
      // Concatenate buckets while nearsorting
      char* level = intermed;
      for (i = 0; i < n_buckets; i++) {
        int64_t j = i ^ (flip >> shrink);
        parms->polisher(localcounts[j], sources[j], level, task->mask, info);
        level += (char*)sources[j+n_buckets] - (char*)sources[j];
      }
    }
  }

  if (parms->finish) {
    // Deal with the thumb index, one bucket at a time if necessary
    int64_t n_thumb = task->n_thumb;
    if (n_thumb > 0 && thumb != NULL) {
      if (task->n_counted >= n_thumb)
        counts_to_thumb(task->n_counted, counts, flip & 1, n_thumb, thumb);
      else if (power >= n_thumb)
        counts_to_thumb(power, localcounts, flip & 1, n_thumb, thumb);
      else if (parms->indexer != NULL) {
        uint64_t n_subthumb = n_thumb - power;
        uint64_t basis = thumb[0];
        int64_t n_output = 0;
        for (i = 0; i < n_buckets; i++) {
          int64_t j = i ^ (flip >> shrink);
          uint64_t* subthumb = thumb + (i << n_subthumb);
          subthumb[0] = basis + n_output;
          parms->indexer(localcounts[j], sources[j], parms->xfield,
                         0, _maskr(n_subthumb), subthumb, info);
          n_output += localcounts[j];
        }
      }
    }
    // Do the compression, one bucket at a time
    char* level = target;
    size_t s_head = task->s_item - task->s_output;
    for (i = 0; i < n_buckets; i++) {
      int64_t j = i ^ (flip >> shrink);
      if (s_head > 0)
        parms->trimmer(localcounts[j], s_head, sources[j], level, task->s_output);
      else
        parms->packer->pack(localcounts[j], sources[j], level, task->s_output);
      level += localcounts[j] * task->s_output;
    }
  }

  if (!parms->polish && !parms->finish)
    repack_buckets(n_buckets, flip >> shrink, sources, intermed);

  // STEP 7: Completion.
  if (plan->subplans[0]) {
    const uint64_t* newcounts = morecounts ? localcounts : counts;
    n = usort_execute(plan->subplans[0], n, intermed, target, NULL, newcounts, thumb);
  }
  return n;

 salvage:
  if (phase > 0) {
    shrink = (phase > parms->n_full);
    power = parms->power - shrink;
    n_buckets = INT64_C(1) << power;
    if (!parms->expand)
      repack_buckets(n_buckets, flip >> shrink, sources, source);
    else {
      const usort_packer_t* packer =
        usort_codelet_packer(task->flags & USORT_GENERIC, (n >> power) + 1, task->s_item);
      target = source;
      for (int64_t i = 0; i < n_buckets; i++) {
        int64_t j = i ^ (flip >> shrink);
        size_t s_padded = (char*)sources[j+n_buckets] - (char*)sources[j];
        int64_t n_items = _divbymul63(s_padded, parms->reciprocal);
        target = packer->pack(n_items, sources[j], target, task->s_item);
      }
    }
  }
  return RETRY_NONUNIFORM;
}

static void
uniform_print(printer_f printer, void* stream, usort_plan_t* plan)
{
  const usort_task_t* task = plan->task;
  const uniform_parms_t* parms = plan->parameters;
  (*printer)(stream, "uniform[%d,%d)(%d,%d%s,%zu+%un)",
             parms->field.low, parms->field.low + parms->field.span,
             parms->power, parms->n_passes, (parms->polish ? "+" : ""),
             excess_scratch(task, parms), task->s_item);
}

UGLOBAL const usort_tactic_t usort_tactic_uniform =
  { "uniform", 1, 1, (USORT_KILLUNIQUES | USORT_AMPLETARGET | USORT_COMPRESS |
                      USORT_DISJOINT | USORT_OVERLAP | USORT_REVERSE | USORT_STABLE),
    &uniform_consider, &uniform_configure, &uniform_execute, &uniform_print };
