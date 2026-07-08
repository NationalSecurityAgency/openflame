#undef NDEBUG
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include "loom.h"

#define PREFIX "affinity-0> "

static int cpu_limit;
static uint64_t option;

void
Check_Partition(void* arg)
{
  const uint64_t* global_mask = arg;

  size_t w = (cpu_limit + 63) / 64;
  uint64_t local_mask[w];
  memset(local_mask, 0, 8 * w);
  int local_limit = loom_get_affinity(option, local_mask);
  assert(local_limit <= cpu_limit);

  if (option == LOOM_CPU_SET)
    printf(PREFIX "thread %d: %016" PRIx64 "\n", loom_thread_id(), local_mask[0]);

  uint64_t local_pop = 0, global_pop = 0;
  for (int i = 0; i < w; i++)
    for (int j = 0; j < 64; j++) {
      local_pop += (local_mask[i] >> j) & 1;
      global_pop += (global_mask[i] >> j) & 1;
    }
  // All local affinity masks should have the same weight
  uint64_t min_pop = Loom_Reduce_Integer(local_pop, LOOM_OP_MIN);
  assert(min_pop == local_pop);

  // They should have union equal to the global mask
  for (int i = 0; i < w; i++) {
    uint64_t all = Loom_Reduce_Integer(local_mask[i], LOOM_OP_OR);
    assert(all == global_mask[i]);
  }

  // If the global mask can be divided equally, the local masks should be disjoint
  if (global_pop % loom_warp_size() == 0) {
    uint64_t total_pop = Loom_Reduce_Integer(local_pop, LOOM_OP_ADD);
    assert(total_pop == global_pop);
  }
}

void
Check_Equality(void* arg)
{
  const uint64_t* global_mask = arg;
  size_t w = (cpu_limit + 63) / 64;
  uint64_t local_mask[w];
  memset(local_mask, 0, 8 * w);
  loom_get_affinity(option, local_mask);

  for (int i = 0; i < w; i++)
    assert(local_mask[i] == global_mask[i]);
}

int
main(int argc, char* argv[])
{
  assert(loom_create(4, 0) == 0);

  for (int i = 0; i < 2; i++) {
    option = i ? LOOM_LOCALITY_SET : LOOM_CPU_SET;
    cpu_limit = loom_get_affinity(LOOM_AVAILABLE + option, NULL);
    assert(cpu_limit > 0);
    uint64_t mask[(cpu_limit + 63) / 64];
    loom_get_affinity(LOOM_AVAILABLE + option, mask);

    loom_enqueue_parallel_with_affinity(4, &Check_Partition, mask, option, mask);
    loom_enqueue_parallel_with_affinity(4, &Check_Equality, mask,
                                        option + LOOM_ENTIRE_SET, mask);
    loom_wait();
  }

  assert(loom_destroy(LOOM_CLEANUP) == 0);
  return 0;
}
