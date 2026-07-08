#include "vprof.h"

#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#if defined(__GNUC__) || defined(__clang__)
// MAX without multiple evaluations of arguments:
#define VPROF_MIN(a, b)  \
  ({                     \
    typeof(a) _a = (a);  \
    typeof(b) _b = (b);  \
    (_a < _b) ? _a : _b; \
  })

#define VPROF_MAX(a, b)  \
  ({                     \
    typeof(a) _a = (a);  \
    typeof(b) _b = (b);  \
    (_a > _b) ? _a : _b; \
  })
#endif

typedef enum {
  VPROF_SAVE_ENABLED,        //!< Saving all samples to disk
  VPROF_SAVE_ALL_DISABLED,   //!< Not saving any newly started samples to disk
  VPROF_SAVE_USER_DISABLED,  //!< Only saving newly started samples created by vprof
} vprof_save_e;

/// Tick rate recorded in vprof samples (1000000000 means time is in nanoseconds)
#define VPROF_TICK_RATE 1000000000L
#define VPROF_EPOCH_INVALID (1L << 63)  //!< Value of an invalid time
#define VPROF_MAX_HOSTNAME_LEN 127      //!< Maximum hostname length to record
#define VPROF_INVALID_STOP ((int64_t)0xffffff55ffffff55L)  //!< Value of an invalid stop
#define VPROF_DETAIL_SILENT -1         //!< No summary or data creation
#define VPROF_DEFAULT_SECONDS (9.0e9)  //!< Default duration for profiling in seconds
#define VPROF_DEFAULT_BUFFER_CAPACITY (1uL << 20)  //!< 32 MiB of samples before flushing

/// Default limit on disk usage for the process in bytes
#define VPROF_DEFAULT_DISK_USAGE_LIMIT (1uL << 34)

#define VPROF_SET_BIT(mask, idx) ((mask[(idx) >> 6]) |= (1uL << ((idx)&0x3f)))
#define VPROF_UNSET_BIT(mask, idx) ((mask[(idx) >> 6]) &= ~(1uL << ((idx)&0x3f)))
#define VPROF_GET_BIT(mask, idx) (((mask[(idx) >> 6]) >> ((idx)&0x3f)) & 1)
#define VPROF_LOCK(var) while (atomic_flag_test_and_set(var))
#define VPROF_UNLOCK(var) atomic_flag_clear(var);

/// Lock around setting module/opcode names
static pthread_mutex_t vprof_name_lock = PTHREAD_MUTEX_INITIALIZER;

static int (*vprof_thread_id)(void);  //!< Function pointer used to get thread id

static char *vprof_module_names[VPROF_NUM_MODULES] = { NULL };
static char *vprof_opcode_names[VPROF_NUM_MODULES][VPROF_NUM_OPCODES] = { { NULL } };
static uint64_t vprof_module_id_mask[(VPROF_NUM_MODULES + 63) / 64] = { 0 };

static atomic_ulong vprof_counts[VPROF_NUM_MODULES][VPROF_NUM_OPCODES] = { { 0 } };
static atomic_ulong vprof_times[VPROF_NUM_MODULES][VPROF_NUM_OPCODES] = { { 0 } };
static atomic_ulong vprof_data[VPROF_NUM_MODULES][VPROF_NUM_OPCODES] = { { 0 } };

static atomic_ulong vprof_init_counter =
    0;  //!< Number of times vprof_init() is called (since vprof_finalize() was called)
static atomic_ulong vprof_sample_idx = 0;  //!< Atomic index into buffer of items

static atomic_long vprof_saver_count =
    0;  //!< Number of threads actively saving samples to memory
static atomic_flag vprof_saver_mutex =
    ATOMIC_FLAG_INIT;  //!< Mutex for updating number of saving threads

static size_t vprof_sample_capacity = 0;        //!< Size of array (in items)
static size_t vprof_total_samples_written = 0;  //!< Number of samples written to disk
static size_t vprof_sample_limit =
    VPROF_DEFAULT_DISK_USAGE_LIMIT /
    sizeof(vprof_t);  //!< Number of samples to write to disk before changing save mode to
                      //!< VPROF_SAVE_USER_DISABLED
static vprof_t *vprof_sample_array = NULL;  //!< Buffer of samples not yet flushed
static char *vprof_dirname = NULL;  //!< Name of directory with files being written
static int64_t vprof_epoch = VPROF_EPOCH_INVALID;  //!< Value holding initial time
static bool vprof_new_module_names = false;        //!< New module names have been seen
static bool vprof_new_opcode_names = false;        //!< New opcode names have been seen
static int vprof_detail = VPROF_DETAIL_SILENT;  //!< Initial detail level (negative value
                                                //!< gives no profile directory)
static bool vprof_summary_enabled = false;      //!< Flag indicating if summary is enabled
static vprof_save_e vprof_save_mode =
    VPROF_SAVE_ALL_DISABLED;            //!< Enum indicating state of data saving
static bool vprof_initialized = false;  //!< Flag indicating if vprof has been initialized
static int64_t vprof_proc_id = -1;      //!< Process id (-1 is uninitialized)
static bool vprof_profile_complete =
    true;  //!< Flag indicating if profiling has been completed

static int64_t vprof_init_start_time = 0L;
static int64_t vprof_interval_start =
    0L;  //!< Default time to enable profiling on local PE
static int64_t vprof_interval_stop =
    0x7fffffffffffffffuL;  //!< Default time to disable profiling on local PE

static void *vprof_calloc(size_t nmemb, size_t size) { return calloc(nmemb, size); }
static void *vprof_realloc(void *ptr, size_t size) { return realloc(ptr, size); }
static void vprof_free(void *ptr) { return free(ptr); }

static inline void vprof_start_internal(vprof_t *sample, int detail, uint16_t thread_id,
                                        bool respect_time_bounds);
static inline void vprof_stop_internal(vprof_t *sample, uint8_t module, uint8_t opcode,
                                       int32_t other_pe, uint64_t data,
                                       bool respect_time_bounds);

static void vprof_clear_summary_state(void)
{
  memset(vprof_counts, 0, sizeof(vprof_counts));
  memset(vprof_times, 0, sizeof(vprof_times));
  memset(vprof_data, 0, sizeof(vprof_data));
}

static char *vprof_str_append(char *comp1, const char *comp2)
{
  size_t len1 = (comp1 == NULL ? 0 : strlen(comp1));
  size_t len2 = strlen(comp2);
  size_t len = len1 + len2 + 1;
  comp1 = vprof_realloc(comp1, len + 1);
  if (comp1) {
    snprintf(&comp1[len1], len2 + 1, "%s", comp2);
  }
  return comp1;
}

static char *vprof_str_join(const char *comp1, const char *comp2)
{
  size_t len = strlen(comp1) + strlen(comp2) + 1;
  char *out = vprof_calloc(len + 1, 1);
  if (out) {
    snprintf(out, len + 1, "%s%s", comp1, comp2);
  }
  return out;
}

static char *vprof_path_join(const char *comp1, const char *comp2)
{
  char *out1 = vprof_str_join(comp1, "/");
  char *out = vprof_str_join(out1, comp2);
  vprof_free(out1);
  return out;
}

static int vprof_nanosleep(long nsec)
{
  const int64_t short_sleep = 1000;
  struct timespec req;

  if (nsec < 1) return 0;

  // minimize code for very short sleeps:
  if (nsec <= short_sleep) {
    req.tv_sec = 0;
    req.tv_nsec = nsec;
    return nanosleep(&req, NULL);
  }

  req.tv_sec = nsec * 1.0e-9;
  req.tv_nsec = nsec - 1.0e9 * req.tv_sec;

  const int max_count = 10;  // we're willing to retry a small number of times

  // Try to sleep the full amount
  for (int count = 0; count < max_count; count++) {
    // Note: investigate clock_nanosleep as well
    struct timespec rem = { 0 };
    if (nanosleep(&req, &rem) < 0) {
      if (EINTR == errno) {
        // Update to nanosleep for remaining time
        req = rem;
      }
    }
    else {
      return 0;  // success
    }
  }

  return -1;  // some kind of failure
}

static inline int64_t vprof_get_time()
{
  int64_t ret;

  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);

  // Being paranoid about the types here (for maximal safety...)
  ret = ts.tv_sec;
  ret *= VPROF_TICK_RATE;
#if (__STDC_VERSION__ >= 201100L)
  _Static_assert(VPROF_TICK_RATE == 1000000000,
                 "VPROF_TICK_RATE is not the value expected for vprof_get_time()");
#endif
  ret += ts.tv_nsec;

  int64_t e = vprof_epoch;  // a private copy
  if (VPROF_EPOCH_INVALID == e) {
    vprof_epoch = e = ret;
  }

  ret = VPROF_MAX(ret - e, 0);  // make sure it's non-negative
  return ret;
}

static int vprof_tid(void)
{
  // Thread id is 0 if no thread id function is provided
  return (NULL == vprof_thread_id) ? 0 : vprof_thread_id();
}

/**
 * @brief Set the internal buffer capacity for samples on this process.
 *
 * @note This function should not be called when there are any outstanding vprof event
 * on any thread, or it is possible that those events will be lost.
 *
 * @note The capacity cannot be 1 or writing will cause an infinite loop of saving a
 * sample and creating a new one for profiling the writing that needs to be immediately
 * flushed. In practice we want the lower limit on the buffer to be significantly larger
 * than 1 so there is not excessive flushing.
 *
 * @param [in] capacity  Number of samples that can be stored in memory before flushing
 * @param [in] is_init   Flag indicating if this is being called by vprof_init() (only
 * true in vprof_init())
 *
 * @return vprof_status  Return vprof status code.
 */
static vprof_status vprof_set_buffer_capacity_internal(uint64_t capacity, bool is_init)
{
  if (capacity < VPROF_MIN_BUFFER_CAPACITY) {
    return VPROF_INVALID_ARGUMENT;
  }
  if (!is_init && !vprof_is_initialized()) {
    return VPROF_UNINITIALIZED;
  }
  // Not thread safe
  if (capacity == vprof_sample_capacity) {
    return VPROF_SUCCESS;
  }
  if (capacity < vprof_sample_idx) {
    // We are about to reduce the size of the buffer below what we have already filled, so
    // flush the buffer.
    vprof_flush();
  }

  if (NULL != vprof_sample_array) {
    vprof_free(vprof_sample_array);
  }

  // 4k align the sample buffer
  size_t alignment = 4096;
  // Allocate multiple of alignment bytes
  size_t allocation_size =
      (capacity * sizeof(*vprof_sample_array) + alignment - 1) / alignment * alignment;

  vprof_sample_array = aligned_alloc(alignment, allocation_size);

  if (NULL == vprof_sample_array) {
    vprof_sample_capacity = 0;
    return VPROF_OUT_OF_MEMORY;
  }
  vprof_sample_capacity = capacity;
  return VPROF_SUCCESS;
}

/**
 * @brief
 *
 * @param arr
 * @param have_lock
 * @return int64_t  Return negative return code on failure or the number of item written.
 */
static int64_t vprof_write(vprof_t *arr)
{
  if (NULL == vprof_dirname) {
    return VPROF_FILE_ERROR;
  }
  if (NULL == arr) {
    // Invalid arr pointer
    return VPROF_INVALID_ARGUMENT;
  }

  int64_t nitems = VPROF_MIN(vprof_sample_capacity, vprof_sample_idx);
  if (nitems <= 0) {
    return VPROF_SUCCESS;
  }

  char proc_id[21] = { 0 };  // Max length of int64_t in decimal is 19
  snprintf(proc_id, 21, "%ld.", vprof_proc_id);

  // Get hostname for this process
  char hostname[VPROF_MAX_HOSTNAME_LEN + 1] = { 0 };
  int ret = gethostname(hostname, VPROF_MAX_HOSTNAME_LEN);
  if (ret < 0) {
    // Fall back to process id
    pid_t pid = getpid();
    snprintf(hostname, VPROF_MAX_HOSTNAME_LEN, "%d", (int)pid);
  }

  // Create path for data file
  char *filename = vprof_str_join(proc_id, hostname);
  char *path = vprof_path_join(vprof_dirname, filename);
  vprof_free(filename);
  if (!path) {
    return VPROF_FILE_ERROR;
  }

  // Open file and create it if needed
  int fd = open(path, O_RDWR | O_APPEND | O_CREAT, S_IRWXU);
  if (fd < 0) {
    vprof_free(path);
    return VPROF_FILE_ERROR;
  }

  vprof_status status = VPROF_SUCCESS;

  // Loop on attempts to write allowing a few failures
  int fail_cnt = 0;
  ssize_t nwritten = 0;
  while (1) {
    size_t to_write = nitems * sizeof(*vprof_sample_array);
    ssize_t this_write = to_write - nwritten;
    if (this_write <= 0) {
      // Nothing left to write
      break;
    }

    ssize_t cnt = pwrite(fd, arr, to_write, nwritten);
    if (cnt <= 0) {
      fail_cnt++;
      if (fail_cnt > 3) {
        status = VPROF_ERROR;
        break;
      }
    }
    else {
      nwritten += cnt;
    }
  }

  // Attempt close
  close(fd);
  vprof_free(path);

  // Reset sample id and save sample around write time if we succeeded
  if (status == VPROF_SUCCESS) {
    // Track total samples written
    vprof_total_samples_written += nitems;
    vprof_sample_idx = 0;
  }

  return (status == VPROF_SUCCESS) ? nitems : status;
}

static vprof_status vprof_save(vprof_t *sample, bool respect_time_bounds)
{
  vprof_status ret = VPROF_SUCCESS;
  if (vprof_sample_capacity < 1) {
    return ret;
  }
  if ((sample->start < vprof_interval_start) && (respect_time_bounds)) {
    // Not ready to save yet
    return ret;
  }
  if ((sample->stop >= vprof_interval_stop) && (respect_time_bounds)) {
    vprof_profile_complete = true;
    return ret;
  }

  uint64_t my_idx = 0;

  // Figure out where to store our sample in memory
  while (1) {

    VPROF_LOCK(&vprof_saver_mutex);
    vprof_saver_count++;
    VPROF_UNLOCK(&vprof_saver_mutex);

    my_idx = vprof_sample_idx++;

    if (my_idx < vprof_sample_capacity) {
      // Simple save sample case, we have our index to update
      vprof_sample_array[my_idx] = *sample;
      vprof_saver_count--;
      break;
    }
    else if (my_idx == vprof_sample_capacity) {

      // Flush samples to disk and save an VPROF_WRITE sample.
      vprof_saver_count--;
      VPROF_LOCK(&vprof_saver_mutex);

      // Wait for all threads to save outstanding samples to memory
      while (vprof_saver_count > 0)
        ;

      vprof_t write_sample;
      vprof_start_internal(&write_sample, 0, vprof_tid(), false);
      int64_t nitems = vprof_write(vprof_sample_array);

      if (nitems < 0) {
        // Failed to write, clear all data so the program can continue.
        fprintf(stderr, "ERROR: Dropping samples vprof_sample_capacity : %ld (%s)\n",
                vprof_sample_capacity, vprof_strerror(nitems));
        vprof_sample_idx = 0;  // Purge samples so we can continue
        ret = VPROF_FILE_ERROR;
      }

      VPROF_UNLOCK(&vprof_saver_mutex);

      vprof_stop_internal(&write_sample, VPROF_MODULE_ID, VPROF_WRITE, VPROF_NO_OTHER_PE,
                          nitems < 0 ? 0 : nitems, false);
    }
    else {
      vprof_saver_count--;
      vprof_nanosleep(1e3);
    }
  }

  if ((vprof_total_samples_written + my_idx > vprof_sample_limit)) {
    // Disable profiling so no new user samples are valid. Samples that were started
    // before reaching the limit will still be saved. vprof samples for finalize and
    // summary will still be saved.
    vprof_save_mode = VPROF_SAVE_USER_DISABLED;
  }

  return ret;
}

static char *vprof_strdup(const char *str)
{
  size_t len = strlen(str);
  char *out = vprof_calloc(len + 1, 1);
  if (out) {
    snprintf(out, len + 1, "%s", str);
  }
  return out;
}

static vprof_status vprof_set_dirname(const char *dirname)
{
  // Check if already set
  if (NULL == vprof_dirname) {

    if (NULL != dirname) {
      vprof_dirname = strdup(dirname);
    }
    else {
      uint64_t timestamp = time(NULL);

#if defined(_GNU_SOURCE)
      size_t baselen = strlen(program_invocation_short_name);
#else
      const char *basename = "prof";
      size_t baselen = strlen(basename);
#endif

      size_t len = baselen;
      if (NULL != dirname) {
        len = VPROF_MAX(len, strlen(dirname));
      }
      len += 22;  // Add space for ".<timestamp>"

      vprof_dirname = (char *)vprof_calloc(len, 1);

      if (vprof_dirname) {
#if defined(_GNU_SOURCE)
        if (program_invocation_short_name != NULL) {
          snprintf(vprof_dirname, len, "%s.%ld", program_invocation_short_name,
                   timestamp);
        }
#else
        snprintf(vprof_dirname, len, "%s.%ld", basename, timestamp);
#endif
      }
      else {
        return VPROF_OUT_OF_MEMORY;
      }
    }
  }
  return VPROF_SUCCESS;
}

static void vprof_write_opcode_map(void)
{
  if ((0 != vprof_proc_id) || (NULL == vprof_dirname)) {
    return;
  }
  if (vprof_new_opcode_names) {
    char *opcode_path = vprof_path_join(vprof_dirname, VPROF_OPCODE_MAP_FILENAME);
    FILE *fp = fopen(opcode_path, "w");
    if (NULL != fp) {
      for (int i = 0; i < VPROF_NUM_MODULES; ++i) {
        for (int op = 0; op < VPROF_NUM_OPCODES; ++op) {
          if (vprof_opcode_names[i][op] != NULL) {
            fprintf(fp, "%d %d %s\n", i, op, vprof_opcode_names[i][op]);
          }
        }
      }
      fclose(fp);
      vprof_new_opcode_names = false;  // Wrote all names to disk
    }
    vprof_free(opcode_path);
  }
  if (vprof_new_module_names) {
    char *module_path = vprof_path_join(vprof_dirname, VPROF_MODULE_MAP_FILENAME);
    FILE *fp = fopen(module_path, "w");
    if (NULL != fp) {
      for (int i = 0; i < VPROF_NUM_MODULES; ++i) {
        if (vprof_module_names[i] != NULL) {
          fprintf(fp, "%d %s\n", i, vprof_module_names[i]);
        }
      }
      fclose(fp);
      vprof_new_module_names = false;  // Wrote all names to disk
    }
    vprof_free(module_path);
  }
}

static void vprof_write_info(int argc, const char **argv)
{
#define VPROF_WRITE_ENV(name)                    \
  if (getenv(name)) {                            \
    fprintf(fp, " " name "=%s\n", getenv(name)); \
  }

  char *info_path = vprof_path_join(vprof_dirname, VPROF_INFO_FILENAME);
  FILE *fp = fopen(info_path, "w");
  if (NULL != fp) {
    char *cmd = NULL;
    for (int i = 0; i < argc; ++i) {
      cmd = vprof_str_append(cmd, " ");
      cmd = vprof_str_append(cmd, argv[i]);
    }
    fprintf(fp, "VPROF VERSION: %s\n", vprof_version());
    fprintf(fp, "VPROF ENVIRONMENT:\n");
    VPROF_WRITE_ENV("VPROF_DETAIL");
    VPROF_WRITE_ENV("VPROF_SUMMARY");
    VPROF_WRITE_ENV("VPROF_TIMES");
    VPROF_WRITE_ENV("VPROF_PE_LIST");
    VPROF_WRITE_ENV("VPROF_DIR");
    VPROF_WRITE_ENV("VPROF_DISABLE_MODULE");
    VPROF_WRITE_ENV("VPROF_DISABLE_DATA");
    VPROF_WRITE_ENV("VPROF_BUF_MB");
    VPROF_WRITE_ENV("VPROF_SAMPLE_CAPACITY");
    VPROF_WRITE_ENV("VPROF_DISK_LIMIT_GB");
    fprintf(fp, "COMMAND:\n");
    fprintf(fp, "%s\n", cmd);
    fprintf(fp, "INITIAL PARAMETERS FOR PROC ID %ld:\n", vprof_proc_id);
    fprintf(fp, " vprof_sample_capacity: %ld\n", vprof_sample_capacity);
    fprintf(fp, " vprof_detail: %d\n", vprof_detail);
    fprintf(fp, " vprof_summary_enabled: %s\n", vprof_summary_enabled ? "YES" : "NO");
    fprintf(fp, " vprof_dirname : %s\n", vprof_dirname);

    fclose(fp);
    vprof_free(cmd);
  }
  vprof_free(info_path);
}

static vprof_status vprof_set_interval(double start, double duration)
{
  // Start after <start> seconds, and stop after <duration> seconds
  vprof_status ret = VPROF_SUCCESS;
  int64_t now = vprof_get_time();

  vprof_interval_start = now + (int64_t)(start * VPROF_TICK_RATE);
  vprof_interval_stop = vprof_interval_start + (int64_t)(duration * VPROF_TICK_RATE);

  if (vprof_interval_start >= vprof_interval_stop) {
    vprof_interval_start = now;
    vprof_interval_stop = (int64_t)VPROF_DEFAULT_SECONDS * VPROF_TICK_RATE;
    ret = VPROF_ERROR;
  }

  return ret;
}

static inline void vprof_start_internal(vprof_t *sample, int detail, uint16_t thread_id,
                                        bool respect_time_bounds)
{
  // Check detail levels
  if ((detail <= vprof_detail) && (vprof_detail >= 0) &&
      ((!vprof_profile_complete) || (!respect_time_bounds))) {
    sample->thread_id = thread_id;
    sample->start = vprof_get_time();
    sample->stop = (uint64_t)vprof_save_mode;  // Save mode at time of start
  }
  else {
    // Record that this start should not have a corresponding stop
    sample->stop = VPROF_INVALID_STOP;
  }
}

static inline void vprof_stop_internal(vprof_t *sample, uint8_t module, uint8_t opcode,
                                       int32_t other_pe, uint64_t data,
                                       bool respect_time_bounds)
{
  if ((sample->stop != VPROF_INVALID_STOP) && (vprof_detail >= 0) &&
      (VPROF_GET_BIT(vprof_module_id_mask, module))) {
    vprof_save_e save = sample->stop;
    sample->stop = vprof_get_time();
    sample->data = data;
    sample->other_pe = other_pe;
    sample->module_id = module;
    sample->opcode = opcode;
    if ((VPROF_SAVE_ENABLED == save) ||
        (!respect_time_bounds && (VPROF_SAVE_USER_DISABLED == save))) {
      vprof_save(sample, respect_time_bounds);
    }
    if (vprof_summary_enabled &&
        ((sample->start >= vprof_interval_start) || (!respect_time_bounds))) {
      atomic_fetch_add(&vprof_times[module][opcode], sample->stop - sample->start);
      atomic_fetch_add(&vprof_counts[module][opcode], 1);
      atomic_fetch_add(&vprof_data[module][opcode], sample->data);
    }
  }
}

// Wrap the finalization code for possible future features that allow for detail level
// of finalization samples.
static inline void vprof_finalize_internal(int detail)
{
  // Time flush
  vprof_t sample;
  vprof_start_internal(&sample, detail, vprof_tid(), false);
  vprof_flush();

  vprof_register_opcode(VPROF_MODULE_ID, VPROF_FIN);
  vprof_stop_internal(&sample, VPROF_MODULE_ID, VPROF_FIN, VPROF_NO_OTHER_PE,
                      VPROF_TICK_RATE, false);
  // Flush final sample (but create new flush sample that doesn't get recorded)
  vprof_flush();

  // Obtain lock to modify internal state variables
  pthread_mutex_lock(&vprof_name_lock);

  // Reset internal values to default values
  vprof_proc_id = -1;
  vprof_initialized = false;
  vprof_save_mode = VPROF_SAVE_ALL_DISABLED;
  vprof_free(vprof_dirname);
  vprof_dirname = NULL;

  vprof_sample_capacity = 0;  // Set the capacity to 0 before we free the buffer
  vprof_free(vprof_sample_array);
  vprof_sample_array = NULL;

  // Free memory for names
  for (int i = 0; i < VPROF_NUM_MODULES; ++i) {
    if (vprof_module_names[i] != NULL) {
      vprof_free(vprof_module_names[i]);
      vprof_module_names[i] = NULL;
    }
    for (int op = 0; op < VPROF_NUM_OPCODES; ++op) {
      if (vprof_opcode_names[i][op] != NULL) {
        vprof_free(vprof_opcode_names[i][op]);
        vprof_opcode_names[i][op] = NULL;
      }
    }
  }

  // Enable vprof_init again
  vprof_init_counter = 0;
  pthread_mutex_unlock(&vprof_name_lock);
}

// BEGIN PUBLIC API

vprof_status vprof_init(int argc, const char **argv, int detail_level, int64_t proc_id,
                        int (*thread_id)(void), const char *dirname)
{
  vprof_status ret = VPROF_SUCCESS;

  // Initialize once on one thread
  if (0 == atomic_fetch_add(&vprof_init_counter, 1)) {
    // Initial detail level
    vprof_detail = detail_level;

    // Enable save to start and update as needed
    vprof_save_mode = VPROF_SAVE_ENABLED;

    vprof_register_module_name(VPROF_MODULE_ID, "vprof");

    bool profile_me = true;
    vprof_proc_id = proc_id;

    // Clear (set to 0) the summary stats for count, times, and data
    vprof_clear_summary_state();
    vprof_purge();

    // Enable all modules
    memset(vprof_module_id_mask, 0xff, sizeof(vprof_module_id_mask));

    // Override detail level with environment before doing any initialization
    char *val = NULL;
    if ((val = getenv("VPROF_DETAIL")) != NULL) {
      int n;
      int summary = 0;
      int save_mode = -1;
      if (1 == sscanf(val, "%d%n", &vprof_detail, &n)) {
        val += n;
        if (1 == sscanf(val, ",%d%n", &summary, &n)) {
          val += n;
          sscanf(val, ",%d", &save_mode);
        }
      }
      if (summary) {
        vprof_enable_summary();
      }
      if (0 <= save_mode) {
        save_mode ? vprof_disable_data() : vprof_enable_data();
      }
    }

    if (vprof_detail <= VPROF_DETAIL_SILENT) {
      // If detail is less than 0, don't profile at all
      return VPROF_SUCCESS;
    }

    if ((val = getenv("VPROF_SUMMARY")) != NULL) {
      int env_summary = atoi(val);
      env_summary ? vprof_enable_summary() : vprof_disable_summary();
    }

    if ((val = getenv("VPROF_DISABLE_DATA")) != NULL) {
      // Assume should be enabled if data files are not being written and VPROF_SUMMARY is
      // not explicitly set
      if (NULL == getenv("VPROF_SUMMARY")) {
        vprof_enable_summary();
      }
      int env_disable_data = atoi(val);
      vprof_save_mode =
          (env_disable_data == 0) ? VPROF_SAVE_ENABLED : VPROF_SAVE_ALL_DISABLED;
    }

    // Handle start, duration...
    if ((val = getenv("VPROF_TIMES")) != NULL) {
      double start = 0;
      double duration = 0;
      int n;
      if (1 == sscanf(val, "%lf%n", &start, &n)) {
        duration = VPROF_DEFAULT_SECONDS;
        val += n;
        sscanf(val, ",%lf", &duration);
      }
      if (vprof_set_interval(start, duration)) {
        fprintf(stderr, "ERROR: Invalid VPROF_TIMES %s\n", val);
      }
    }

    // Handle PE list
    if ((val = getenv("VPROF_PE_LIST")) != NULL) {
      char *ptr, delim[] = " ,\t\n";

      profile_me = false;  // only selected PEs

      // we interpret a string of the form 0,2-5,9,12-20,...
      ptr = strtok(val, delim);
      while (NULL != ptr) {
        int pe0, pe1, stride, n;
        if (1 == sscanf(ptr, "%d%n", &pe0, &n)) {
          pe0 = VPROF_MAX(pe0, 0);
          pe1 = pe0;
          stride = 1;
          ptr += n;
          if (2 == sscanf(ptr, "-%d:%d", &pe1, &stride)) {
            // require non-negative stride
            stride = VPROF_MAX(stride, 1);
          }
          else if (1 == sscanf(ptr, "-%d", &pe1)) {
            stride = 1;
          }
          if (pe0 <= pe1) {
            if (pe0 <= proc_id && proc_id <= pe1 &&  // inside the interval
                0 == ((proc_id - pe0) % stride))     // matches the stride
              profile_me = true;
          }
        }

        // get next
        ptr = strtok(NULL, delim);
      }
    }

    // Handle module list
    if ((val = getenv("VPROF_DISABLE_MODULE")) != NULL) {
      char *ptr, delim[] = " ,\t\n";

      // we interpret a string of the form 0,2-5,9,12-20,...
      ptr = strtok(val, delim);
      while (NULL != ptr) {
        int module0, module1, stride, n;
        if (1 == sscanf(ptr, "%d%n", &module0, &n)) {
          module0 = VPROF_MAX(module0, 0);
          module1 = module0;
          stride = 1;
          ptr += n;
          if (2 == sscanf(ptr, "-%d:%d", &module1, &stride)) {
            // require non-negative stride
            stride = VPROF_MAX(stride, 1);
          }
          else if (1 == sscanf(ptr, "-%d", &module1)) {
            stride = 1;
          }
          if (module0 <= module1) {
            for (int mod = module0; mod <= VPROF_MIN(255, module1); mod += stride) {
              vprof_disable_module(mod);
            }
          }
          // get next token
          ptr = strtok(NULL, delim);
        }
      }
    }

    vprof_profile_complete = (profile_me) ? false : true;
    if (vprof_profile_complete) {
      // Done on this PE
      vprof_detail = VPROF_DETAIL_SILENT;
    }

    if (NULL != thread_id) {
      vprof_thread_id = thread_id;
    }

    // Set up for saving data disk
    if (VPROF_SAVE_ALL_DISABLED != vprof_save_mode) {

      size_t buf_sample_count = VPROF_DEFAULT_BUFFER_CAPACITY;

      if ((val = getenv("VPROF_BUF_MB")) != NULL) {
        double mb = atof(val);
        buf_sample_count = VPROF_MAX(VPROF_MIN_BUFFER_CAPACITY,
                                     (size_t)(mb * (1uL << 20) / sizeof(vprof_t)));
      }

      if ((val = getenv("VPROF_SAMPLE_CAPACITY")) != NULL) {
        if (NULL != getenv("VPROF_BUF_MB")) {
          fprintf(stderr,
                  "WARNING: Using VPROF_SAMPLE_CAPACITY environment variable and "
                  "ignoring VPROF_BUF_MB environment variable.\n");
        }
        buf_sample_count = atoi(val);
        buf_sample_count = VPROF_MAX(VPROF_MIN_BUFFER_CAPACITY, buf_sample_count);
      }

      if ((val = getenv("VPROF_DISK_LIMIT_GB")) != NULL) {
        double gb = atof(val);
        vprof_set_disk_limit((size_t)(gb * (1uL << 30)));
      }

      if ((NULL == vprof_sample_array) || (buf_sample_count != vprof_sample_capacity)) {
        // Not yet allocated or environment variable is set
        ret = vprof_set_buffer_capacity_internal(buf_sample_count, true);
        if (VPROF_SUCCESS != ret) {
          return ret;
        }
      }

      // Override directory name with environment variable. NOTE: This needs to agree on
      // directory name across all PEs if it doesn't, then data may be written across
      // multiple directories. This would probably be due to user error or some sort.
      if ((val = getenv("VPROF_DIR")) != NULL) {
        size_t len = strlen(val) + 1;
        vprof_dirname = (char *)vprof_calloc(len, 1);
        memcpy(vprof_dirname, val, len);
      }
      else {
        if (VPROF_SUCCESS != (ret = vprof_set_dirname(dirname))) {
          return ret;
        }
      }

      if (vprof_proc_id == 0) {
        int mkdir_ret = mkdir(vprof_dirname, S_IRWXU);
        if (mkdir_ret < 0) {
          vprof_detail = VPROF_DETAIL_SILENT;
          vprof_free(vprof_dirname);
          vprof_dirname = NULL;
          ret = VPROF_FILE_ERROR;
          fprintf(stderr,
                  "WARNING: Failed to make directory (%d: %s), profiling is disabled\n",
                  ret, strerror(errno));
        }
        else {
          vprof_write_info(argc, argv);
          fprintf(stderr, "INFO: vprof data dir : %s\n", vprof_dirname);
        }
      }
    }
    vprof_initialized = true;
  }

  if (vprof_initialized) {
    vprof_init_start_time = vprof_get_time();
    vprof_t sample;
    vprof_start_internal(&sample, 0, vprof_tid(), false);
    vprof_register_opcode(VPROF_MODULE_ID, VPROF_INIT);
    // Register write opcode so we don't have to later when we flush
    vprof_register_opcode(VPROF_MODULE_ID, VPROF_WRITE);
    vprof_stop_internal(&sample, VPROF_MODULE_ID, VPROF_INIT, VPROF_NO_OTHER_PE,
                        VPROF_TICK_RATE, false);
  }
  return ret;
}

const char *vprof_strerror(vprof_status status)
{
  switch (status) {
    case VPROF_SUCCESS:
      return "VPROF_SUCCESS";
    case VPROF_ERROR:
      return "VPROF_ERROR";
    case VPROF_OUT_OF_MEMORY:
      return "VPROF_OUT_OF_MEMORY";
    case VPROF_INVALID_ARGUMENT:
      return "VPROF_INVALID_ARGUMENT";
    case VPROF_FILE_ERROR:
      return "VPROF_FILE_ERROR";
    case VPROF_SAVE_ERROR:
      return "VPROF_SAVE_ERROR";
    case VPROF_MODULE_NAME_CONFLICT:
      return "VPROF_MODULE_NAME_CONFLICT";
    case VPROF_UNINITIALIZED:
      return "VPROF_UNINITIALIZED";
  }
  return "UNKNOWN STATUS";
}

vprof_t vprof_new(int detail)
{
  vprof_t ret = { 0 };
  vprof_start_internal(&ret, detail, vprof_tid(), true);
  return ret;
}

vprof_t vprof_new_for_thread(int detail, uint16_t thread_id)
{
  vprof_t ret = { 0 };
  vprof_start_internal(&ret, detail, thread_id, true);
  return ret;
}

void vprof_start(vprof_t *sample, int detail)
{
  vprof_start_internal(sample, detail, vprof_tid(), true);
}

void vprof_start_for_thread(vprof_t *sample, int detail, uint16_t thread_id)
{
  vprof_start_internal(sample, detail, thread_id, true);
}

void vprof_stop_named(vprof_t *sample, uint8_t module, uint8_t opcode, const char *name,
                      int32_t other_pe, uint64_t data)
{
  vprof_stop_internal(sample, module, opcode, other_pe, data, true);
  if (vprof_detail >= 0) {
    vprof_register_opcode_name(module, opcode, name);
  }
}

vprof_status vprof_register_module_name(uint8_t module, const char *name)
{
  if (NULL == name) {
    return VPROF_INVALID_ARGUMENT;
  }
  // Name is not NULL
  if (NULL == vprof_module_names[module]) {
    pthread_mutex_lock(&vprof_name_lock);
    if (NULL == vprof_module_names[module]) {
      // NOTE: we copy the name since we don't know the scope of the name
      vprof_module_names[module] = vprof_strdup(name);
      vprof_new_module_names = true;
    }
    pthread_mutex_unlock(&vprof_name_lock);
    return VPROF_SUCCESS;
  }
  else {
    // Name is not null and module name is already claimed
    if (0 == strcmp(name, vprof_module_names[module])) {
      return VPROF_SUCCESS;
    }
    return VPROF_MODULE_NAME_CONFLICT;
  }
  return VPROF_ERROR;  // Can only register names once
}

vprof_status vprof_register_opcode_name(uint8_t module, uint8_t opcode, const char *name)
{
  if ((NULL == vprof_opcode_names[module][opcode]) && (NULL != name)) {
    pthread_mutex_lock(&vprof_name_lock);
    if (NULL == vprof_opcode_names[module][opcode]) {
      // NOTE: we copy the name since we don't know the scope of the name
      vprof_opcode_names[module][opcode] = vprof_strdup(name);
      vprof_new_opcode_names = true;
    }
    pthread_mutex_unlock(&vprof_name_lock);
    return VPROF_SUCCESS;
  }
  if (NULL == name) {
    return VPROF_INVALID_ARGUMENT;
  }
  return VPROF_ERROR;  // Can only register names once
}

void vprof_flush(void)
{
  // Lock flushing to prevent writing multiple times
  vprof_t sample;
  vprof_start_internal(&sample, 0, vprof_tid(), false);
  VPROF_LOCK(&vprof_saver_mutex);
  // Wait until no threads are saving data to memory
  while (vprof_saver_count > 0)
    ;
  int64_t nitems = vprof_write(vprof_sample_array);
  vprof_write_opcode_map();
  VPROF_UNLOCK(&vprof_saver_mutex);
  vprof_stop_internal(&sample, VPROF_MODULE_ID, VPROF_WRITE, VPROF_NO_OTHER_PE,
                      nitems < 0 ? 0 : nitems, false);
}

void vprof_purge(void)
{
  // Reset sample counter to 0
  vprof_sample_idx = 0;
}

vprof_status vprof_mp_timestamp_dirname(char *dirname, size_t size, const char *basename,
                                        int64_t (*reduce_sum)(int64_t), int num_procs)
{
  // Agree on dirname
  uint64_t timestamp = time(NULL);
  timestamp = reduce_sum(timestamp) / num_procs;
  memset(dirname, 0, size);
  int num_character_written = snprintf(dirname, size, "%s.%ld", basename, timestamp);
  return (num_character_written >= (int)size) ? VPROF_ERROR : VPROF_SUCCESS;
}

void vprof_mp_sync_start(void (*barrier)(void))
{
  vprof_register_opcode(VPROF_MODULE_ID, VPROF_SYNC_START);

  for (int i = 0; i < VPROF_CONTROL_COUNT; i++) {
    barrier();
    vprof_t sample;
    vprof_start_internal(&sample, 0, vprof_tid(), false);
    vprof_stop_internal(&sample, VPROF_MODULE_ID, VPROF_SYNC_START, VPROF_NO_OTHER_PE,
                        VPROF_TICK_RATE, false);
  }
}

void vprof_mp_sync_end(void (*barrier)(void))
{
  vprof_register_opcode(VPROF_MODULE_ID, VPROF_SYNC_END);

  for (int i = 0; i < VPROF_CONTROL_COUNT; i++) {
    barrier();
    vprof_t sample;
    vprof_start_internal(&sample, 0, vprof_tid(), false);
    vprof_stop_internal(&sample, VPROF_MODULE_ID, VPROF_SYNC_END, VPROF_NO_OTHER_PE,
                        VPROF_TICK_RATE, false);
  }
}

void vprof_summarize(FILE *fp)
{
  if ((vprof_detail < 0) || (!vprof_is_summary_enabled())) {
    return;
  }

  vprof_t sample;
  vprof_start_internal(&sample, 0, vprof_tid(), false);
  int max_name_len = 20;
  int max_data_len = 15;
  // Find max width of name and data fields
  for (int i = 0; i < VPROF_NUM_MODULES; ++i) {
    for (int op = 0; op < VPROF_NUM_OPCODES; ++op) {
      if ((vprof_opcode_names[i][op] != NULL) && (vprof_counts[i][op] > 0)) {
        max_name_len = VPROF_MAX(max_name_len, (int)strlen(vprof_opcode_names[i][op]));
        int data_len = snprintf(NULL, 0, "%ld", vprof_data[i][op]);
        max_data_len = VPROF_MAX(max_data_len, data_len);
      }
    }
  }
  // Limit the width
  max_name_len = VPROF_MIN(64, max_name_len);

  int total_line_len = snprintf(NULL, 0, "%*s : %15s %15s %*s %15s %15s\n", max_name_len,
                                "name", "time(sec)", "samples", max_data_len,
                                "total data", "data/sec", "sec/sample") -
                       1;
  uint64_t active_opcodes = 0;

  // Across all modules find modules that have data saved
  for (int i = 0; i < VPROF_NUM_MODULES; ++i) {
    bool module_used = false;
    for (int op = 0; op < VPROF_NUM_OPCODES; ++op) {
      if ((vprof_opcode_names[i][op] != NULL) && (vprof_counts[i][op] > 0)) {
        module_used = true;
      }
    }
    if (module_used) {
      // Print module name if it has one, otherwise use the module id
      if (vprof_module_names[i]) {
        fprintf(fp, "\n%s:\n", vprof_module_names[i]);
      }
      else {
        fprintf(fp, "\nMODULE %3d:\n", i);
      }
      fprintf(fp, "%*s : %15s %15s %*s %15s %15s\n", max_name_len, "name", "time(sec)",
              "samples", max_data_len, "total data", "data/sec", "sec/sample");
      for (int j = 0; j < total_line_len; ++j) {
        fprintf(fp, "-");
      }
      fprintf(fp, "\n");
    }
    for (int op = 0; op < VPROF_NUM_OPCODES; ++op) {
      if ((vprof_opcode_names[i][op] != NULL) && (vprof_counts[i][op] > 0)) {
        active_opcodes++;
        double secs = (double)vprof_times[i][op] / VPROF_TICK_RATE;
        uint64_t count = vprof_counts[i][op];
        uint64_t data = vprof_data[i][op];
        fprintf(fp, "%*s : %15.5lf %15ld %*ld %15.5g %15.5g\n", max_name_len,
                vprof_opcode_names[i][op], secs, count, max_data_len, data, data / secs,
                secs / count);
      }
    }
    if (module_used) {
      for (int j = 0; j < total_line_len; ++j) {
        fprintf(fp, "-");
      }
      fprintf(fp, "\n");
    }
  }

  int64_t now = vprof_get_time();
  fprintf(fp, "%*s : %15.5g\n", max_name_len, "Total wall time",
          (double)(now - vprof_init_start_time) / VPROF_TICK_RATE);
  for (int j = 0; j < total_line_len; ++j) {
    fprintf(fp, "-");
  }
  fprintf(fp, "\n");

  vprof_register_opcode(VPROF_MODULE_ID, VPROF_SUMMARIZE);
  vprof_stop_internal(&sample, VPROF_MODULE_ID, VPROF_SUMMARIZE, VPROF_NO_OTHER_PE,
                      active_opcodes, false);
}

void vprof_summarize_proc(FILE *fp, int64_t who)
{
  if (who == vprof_proc_id) {
    vprof_summarize(fp);
  }
}

void vprof_mp_summarize(FILE *fp, void (*barrier)(void), int64_t (*reduce_sum)(int64_t))
{
  vprof_t sample = vprof_new(0);
  uint64_t num_classes_used = 0;
  barrier();
  // Summary time will be slightly different from visualizer because of interpolation done
  // by visualizer.
  uint64_t(*times)[VPROF_NUM_OPCODES] =
      (uint64_t(*)[VPROF_NUM_OPCODES])vprof_get_summary_times();
  uint64_t(*counts)[VPROF_NUM_OPCODES] =
      (uint64_t(*)[VPROF_NUM_OPCODES])vprof_get_summary_counts();
  uint64_t(*data)[VPROF_NUM_OPCODES] =
      (uint64_t(*)[VPROF_NUM_OPCODES])vprof_get_summary_data();

  // Gather across PEs into PE0
  int original_detail = vprof_get_detail();
  vprof_set_detail(-1);
  for (int i = 0; i < VPROF_NUM_MODULES; ++i) {
    // Check if module was used on any PE
    int64_t used = 0;
    for (int op = 0; op < VPROF_NUM_OPCODES; ++op) {
      if (counts[i][op] > 0) used = 1;
    }
    used = reduce_sum(used);
    if (used) {
#if (__STDC_VERSION__ >= 201100L)
      _Static_assert(VPROF_NUM_OPCODES == 256,
                     "Number of opcodes is not 256, need to fix this");
#endif
      for (int j = 0; j < VPROF_NUM_OPCODES; j += 16) {
        int64_t class_used = 0;
        for (int k = 0, op = j; k < 16; ++k, ++op) {
          if (counts[i][op] > 0) class_used = 1;
        }
        class_used = reduce_sum(class_used);
        if (class_used) {
          num_classes_used++;
          for (int k = 0, op = j; k < 16; ++k, ++op) {
            uint64_t *val = &times[i][op];
            *val = reduce_sum(*val);
            val = &counts[i][op];
            *val = reduce_sum(*val);
            val = &data[i][op];
            *val = reduce_sum(*val);
          }
        }
      }
    }
  }
  vprof_set_detail(original_detail);

  if (0 == vprof_proc_id) {
    // Summarize only on PE 0
    vprof_summarize(fp);
  }
  barrier();

  vprof_register_opcode(VPROF_MODULE_ID, VPROF_MP_SUMMARIZE);
  vprof_stop_internal(&sample, VPROF_MODULE_ID, VPROF_MP_SUMMARIZE, VPROF_NO_OTHER_PE,
                      num_classes_used, false);
}

void vprof_finalize(void) { vprof_finalize_internal(0); }

// Getters and setters for internal state
bool vprof_is_initialized(void) { return vprof_initialized; }
bool vprof_is_profiling_complete(void) { return vprof_profile_complete; }
int64_t vprof_get_proc_id(void) { return vprof_proc_id; }
int vprof_get_detail(void) { return vprof_detail; }
void vprof_set_detail(int detail) { vprof_detail = detail; }
void vprof_enable_module(uint8_t module_id)
{
  VPROF_SET_BIT(vprof_module_id_mask, module_id);
}
void vprof_disable_module(uint8_t module_id)
{
  VPROF_UNSET_BIT(vprof_module_id_mask, module_id);
}
void vprof_enable_data(void) { vprof_save_mode = VPROF_SAVE_ENABLED; }
void vprof_disable_data(void) { vprof_save_mode = VPROF_SAVE_ALL_DISABLED; }
bool vprof_is_data_enabled(void) { return VPROF_SAVE_ENABLED == vprof_save_mode; }
void vprof_enable_summary(void) { vprof_summary_enabled = true; }
void vprof_disable_summary(void) { vprof_summary_enabled = false; }
bool vprof_is_summary_enabled(void) { return vprof_summary_enabled; }
const char *vprof_version(void) { return VPROF_VERSION; }
int vprof_major_version(void) { return VPROF_MAJOR_VERSION; }
int vprof_minor_version(void) { return VPROF_MINOR_VERSION; }
int vprof_patch_version(void) { return VPROF_PATCH_VERSION; }
char *vprof_get_dirname(void)
{
  return (NULL == vprof_dirname) ? NULL : strdup(vprof_dirname);
}
const char **vprof_get_module_names(void) { return (const char **)vprof_module_names; }
const char **vprof_get_opcode_names(void) { return (const char **)vprof_opcode_names; }
uint64_t *vprof_get_summary_times(void) { return (uint64_t *)vprof_times; }
uint64_t *vprof_get_summary_counts(void) { return (uint64_t *)vprof_counts; }
uint64_t *vprof_get_summary_data(void) { return (uint64_t *)vprof_data; }
size_t vprof_get_buffer_capacity(void) { return vprof_sample_capacity; }
vprof_status vprof_set_buffer_capacity(size_t capacity)
{
  return vprof_set_buffer_capacity_internal(capacity, false);
}
void vprof_set_disk_limit(size_t max_bytes)
{
  vprof_sample_limit = max_bytes / sizeof(vprof_t);
}
size_t vprof_get_sample_saved_count(void)
{
  return vprof_total_samples_written + VPROF_MIN(vprof_sample_capacity, vprof_sample_idx);
}
