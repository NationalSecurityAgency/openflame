// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// A simple loom hardware module for MacOS.  Since MacOS does not support
// thread binding, all we do is count hardware thread units ("logical
// CPUs") and cores ("physical CPUs").  Both LOOM_CPU_SET and
// LOOM_LOCALITY_SET are interpreted as masks of thread units.
//
// The indexing of LOOM_CPU_SET places the thread units for a given core at
// a stride of (# of physical cores), whereas LOOM_LOCALITY_SET places them
// consecutively.  For example, suppose that the hardware offers 4 physical
// cores and 8 logical cores.  Then a mask of 0x0F for LOOM_CPU_SET asks
// for 4 cores with 1 thread per core, whereas 0x0F for LOOM_LOCALITY_SET
// asks for 2 cores with 2 threads per core.  The primary effect is that
// loom_default_threads() returns the requested number of (physical) cores,
// but the default initial core depth is also affected.


#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/types.h>
#include <sys/sysctl.h>

#include "hardware.h"
#include "hw/internal.h"

// Global state
static bool hw_valid;
static int physical_cores;
static int logical_cores;

static int
get_system_value(const char* name)
{
  int value = 0;
  size_t value_size = sizeof(value);
  sysctlbyname(name, &value, &value_size, NULL, 0);
  return value;
}

static int
update_cores_from_environment(const char* name, bool local)
{
  char* value = getenv(name);
  if (value == NULL)
    return 1;

  uint64_t* mask = NULL;
  int count = 0, weight = 0;
  int err = loom_parse_hex(&mask, &count, &weight, value);
  if (err || weight == 0) {
    free(mask);
    return 1;
  }

  const int hyper = logical_cores / physical_cores;
  int physical = 0;
  for (int i = 0; i < physical_cores; i++) {
    bool present = false;
    for (int j = 0; j < hyper; j++) {
      int k = local ? hyper * i + j : i + physical_cores * j;
      if (k < count)
        present |= (mask[k >> 6] >> (k & 63)) & 1;
    }
    physical += present;
  }

  physical_cores = physical;
  logical_cores = weight;
  free(mask);
  return 0;
}

int
loom_hw_create(void)
{
  if (hw_valid)
    return 0;

  physical_cores = get_system_value("hw.physicalcpu_max");
  logical_cores = get_system_value("hw.logicalcpu_max");
  if (physical_cores == 0 || logical_cores == 0)
    return 1;

  if (update_cores_from_environment("LOOM_CPU_SET", false))
    update_cores_from_environment("LOOM_LOCALITY_SET", true);

  hw_valid = true;
  return 0;
}

int
loom_hw_destroy(void)
{
  hw_valid = false;
  return 0;
}

int
loom_hw_default_threads(void)
{
  return hw_valid ? physical_cores : 1;
}

int
loom_hw_depth(void)
{
  return 3;
}

int
loom_hw_at_level(int level)
{
  switch (level) {
  case 0: return 1;
  case 1: return hw_valid ? physical_cores : 1;
  case 2: return hw_valid ? logical_cores : 1;
  default: return 0;
  }
}

int
loom_hw_bind(int level, int thread_id, int thread_count)
{
  return 1;  // can't do it
}

int
loom_hw_restore_binding(void)
{
  return 0;  // nothing to do
}

int
loom_hw_get_executing_cpu_os_id(void)
{
  return -1;  // not generally possible on MacOS
}
