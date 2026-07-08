#include "mpp_utilV4.h"
#include "mpp_utilV4_private.h"

#ifdef MPP_WITH_PROFILING

#define MPP_MAX_PROF_DIR_LEN 512

#define MPP_DEFAULT_DISK_USAGE_LIMIT (1ul << 40) // 1 TiB

void mpp_profile_start_fcn(mpp_profile_t *sample) { vprof_start(sample, 0); }
void mpp_profile_start_detail_fcn(mpp_profile_t *sample, int detail) {
  vprof_start(sample, detail);
}

void mpp_profile_stop_fcn(mpp_profile_t *sample, int opcode, int32_t other_pe,
                          uint64_t data, bool is_raw_sample) {
  vprof_mp_stop(sample, MPP_MODULE_ID, opcode, other_pe, data);
}

void mpp_profile_stop_named_fcn(mpp_profile_t *sample, int opcode,
                                const char *name, int32_t other_pe,
                                uint64_t data) {
  vprof_stop_named(sample, MPP_MODULE_ID, opcode, name, other_pe, data);
}

void mpp_profile_flush(void) { vprof_flush(); }

void mpp_profile_purge(void) { vprof_purge(); }

static int int_mpp_tid(void) {
  int tid = (int)mpp_tid();
  // mpp_tid() returns -1 when threading is unavailable. Use thread_id 0 in that
  // case for profiling purposes.
  return (tid == -1) ? 0 : tid;
}

static void mpp_barrier_wrapper(void) { mpp_barrier(1); }

void mpp_profile_init(char *argv[], int argc) {

  vprof_register_module_name(MPP_MODULE_ID, "mpp_utilV4");
  char *prog = strdup(argv[0]);
  char *directory_basename = basename(prog);
  char profile_dir[MPP_MAX_PROF_DIR_LEN + 1] = {0};
  vprof_status ret =
    vprof_mp_timestamp_dirname(profile_dir, MPP_MAX_PROF_DIR_LEN,
                               directory_basename, mpp_accum_long, PROCS);

  if (ret != VPROF_SUCCESS) {
    mprint_all(0, "Profile dirname error (%s)\n", vprof_strerror(ret));
    return;
  }

  // Default profiling to off
  vprof_init(argc, (const char **)argv, -1, MY_PROC, int_mpp_tid, profile_dir);

  free(prog);

  // Limit the number of total bytes that can be written to disk
  char *val = NULL;

  int64_t active_procs = PROCS;
  size_t disk_usage_limit = MPP_DEFAULT_DISK_USAGE_LIMIT;

  bool set_limit = true;
  if ((val = getenv("MPP_PROFILE_DISK_LIMIT_GB")) != NULL) {
    double gb = atof(val);
    disk_usage_limit = (size_t)(gb * (1uL << 30));
  } else if ((val = getenv("VPROF_DISK_LIMIT_GB")) != NULL) {
    // Per process disk limit was set by user AND limit for job is not set. Do
    // not call vprof_set_disk_limit().
    set_limit = false;
  }

  if (set_limit) {
    active_procs = mpp_accum_long(vprof_is_profiling_complete() ? 0 : 1);
    if (0 < active_procs) {
      size_t per_process_disk_limit = disk_usage_limit / active_procs;
      vprof_set_disk_limit(per_process_disk_limit);
    }
  }

  // do some barriers, in particular to get the profiling on a consistent
  // time-base we have to use raw profiling routines here since we cannot
  // assume profiling includes this startup time (e.g. if the user asked for
  // some startup delay)
  vprof_mp_sync_start(mpp_barrier_wrapper);
}

static char *gather_name(const char *name) {
  // Get the name from other PEs and return a pointer on PE 0 which should be
  // free'd with free().
  char *new_name = NULL;
  int64_t pe_with_name = mpp_min_long((NULL != name) ? MY_PROC : PROCS);

  if (0 < pe_with_name && pe_with_name < PROCS) {
    // Get module name from other PE

    int64_t name_len =
        mpp_max_long((MY_PROC == pe_with_name) ? strlen(name) : 0);

    long calloc_failed = 0;
    if ((MY_PROC == 0) && (NULL == name)) {
      // Allocate space for new name
      new_name = (char *)calloc(name_len + 1, 1);
      if (NULL == new_name) {
        calloc_failed = 1;
      }
    }
    calloc_failed = mpp_accum_long(calloc_failed);

    // NOTE: Pass NULL to mpp_buffered_broadcast_string for PEs that don't
    // need the string
    if (false == calloc_failed) {
      char *register_name = (0 == MY_PROC) ? new_name : NULL;
      if (MY_PROC == pe_with_name) {
        register_name = (char *)name;
      }
      mpp_buffered_broadcast_string(register_name, pe_with_name);
    }
  }
  return new_name;
}

void mpp_profile_fin(void) {
  // Turn off profiling while doing this
  int original_detail = vprof_get_detail();
  vprof_set_detail(-1);
  const char **mod_names = vprof_get_module_names();

  const char **opcode_names = vprof_get_opcode_names();
  const char *(*op_names)[VPROF_NUM_OPCODES] =
      (const char *(*)[VPROF_NUM_OPCODES])opcode_names;

  for (int i = 0; i < VPROF_NUM_MODULES; i++) {
    // Check if module was used on any PE
    int64_t used = 0;
    for (int op = 0; op < VPROF_NUM_OPCODES; ++op) {
      if (op_names[i][op] != NULL) {
        used = 1;
      }
    }
    used = mpp_accum_long(used);
    if (!used) {
      continue;
    }

    char *module_name = gather_name(mod_names[i]);
    if ((0 == MY_PROC) && (NULL != module_name)) {
      vprof_register_module_name(i, module_name);
    }
    free(module_name);

    for (int j = 0; j < VPROF_NUM_OPCODES; j += 16) {
      int64_t class_used = 0;
      for (int k = 0, op = j; k < 16; ++k, ++op) {
        if (NULL != op_names[i][op]) {
          class_used = 1;
        }
      }
      class_used = mpp_accum_long(class_used);
      if (!class_used) {
        continue;
      }
      for (int k = 0, op = j; k < 16; ++k, ++op) {
        char *opcode_name = gather_name(op_names[i][op]);
        if ((0 == MY_PROC) && (NULL != opcode_name)) {
          vprof_register_opcode_name(i, op, opcode_name);
        }
        free(opcode_name);
      }
    }
  }
  vprof_set_detail(original_detail);
  vprof_mp_summarize(stdout, mpp_barrier_wrapper, mpp_accum_long);
  vprof_mp_sync_end(mpp_barrier_wrapper);

  vprof_finalize();
}

#else // ndef MPP_WITH_PROFILING

void mpp_profile_start_fcn(mpp_profile_t *sample) {}

void mpp_profile_start_detail_fcn(mpp_profile_t *sample, int detail) {}

void mpp_profile_stop_fcn(mpp_profile_t *sample, int opcode, int32_t other_pe,
                          uint64_t data, bool is_raw_sample) {}

void mpp_profile_stop_named_fcn(mpp_profile_t *sample, int opcode,
                                const char *name, int32_t other_pe,
                                uint64_t data) {}

void mpp_profile_flush(void) {}

void mpp_profile_purge(void) {}

void mpp_profile_init(char *argv[], int argc) {}

void mpp_profile_fin(void) {}

#endif // End: def / ndef MPP_WITH_PROFILING
