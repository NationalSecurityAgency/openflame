#include "worker.h"
#include <bitops.h>
#include <loom.h>
#include <stdatomic.h>
#include <vprof.h>

static uint8_t MODULE_ID = 1;  // Libraries use non-zero module id values

#define prof_stop(sample, usr_opcode, data) \
  vprof_stop(sample, MODULE_ID, usr_opcode, data)

enum { prof_outer = 17, prof_work = 128 };

void worker_vprof_init(uint8_t module_id)
{
  MODULE_ID = module_id;
  vprof_register_module_name(MODULE_ID, "worker");
}

void Thread_Work(uint64_t work)
{
  vprof_t outer_sample = vprof_new(1);
  uint64_t my_cnt = 0;
  static atomic_ulong idx = 0;
  if (loom_global_id() == 0) {
    idx = 0;
  }
  Loom_Barrier();
  brand_t br;
  brand_init(&br, loom_global_id());
  uint64_t work_chunk = 1ul << 10;
  uint64_t my_sum = 0;
  while (1) {
    uint64_t my_idx = atomic_fetch_add(&idx, work_chunk);
    if (my_idx >= work) {
      break;
    }
    // Do some thread work
    vprof_t sample = vprof_new(2);
    for (uint64_t i = 0; i < work_chunk; ++i) {
      my_sum += brand(&br);
    }
    my_cnt += work_chunk;
    prof_stop(&sample, prof_work, work_chunk);
  }
  if (0 == my_sum) {
    printf("My sum is 0\n");
  }
  prof_stop(&outer_sample, prof_outer, my_cnt);
}
