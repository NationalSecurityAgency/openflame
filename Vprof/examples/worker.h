#pragma once
#include <loom.h>
#include <stdint.h>

void worker_vprof_init(uint8_t module_id);

void Thread_Work(uint64_t work);
LOOMIFY_PARALLEL(, Thread_Work, uint64_t, work)