/**
 * @file vis_io.c
 * @brief Functions to load data from files
 */

#include <errno.h>
#include "vis_private.h"

#define MS_SORTTYPE profile_t
#define MS_SORTKEY  stop
#include <multisort.h>

bool swap_bytes = false;

typedef struct scan_t {
  int64_t  nitems;
  int64_t  first_init_stop;
  int64_t  last_init_stop;
  int64_t  first_fin_stop;
  int64_t  last_fin_stop;
  uint64_t clock_rate;
} scan_t;

#define CHUNK_NITEMS 4096

#define SET_BIT(mask, idx)   ((mask[(idx) / 64]) |= (1uL << ((idx)&0x3f)))
#define UNSET_BIT(mask, idx) ((mask[(idx) / 64]) &= ~(1uL << ((idx)&0x3f)))
#define GET_BIT(mask, idx)   (((mask[(idx) / 64]) >> ((idx)&0x3f)) & 1)

static uint64_t module_id_mask[(VPROF_NUM_MODULES + 63) / 64] = { 0 };

/**
 * Byte swap the fields in a profile_t.
 *
 * @param sample  A profile_t sample to byte swap.
 */
static profile_t
swapProfileBytes(profile_t *sample)
{
  uint64_t *sample64  = (uint64_t *)sample;
  profile_t outsample = { 0 };

  uint64_t *out64  = (uint64_t *)&outsample;
  size_t    nwords = sizeof(profile_t) / sizeof(uint64_t);

  for (size_t i = 0; i < nwords; ++i) {
    out64[i] = _byteswap64(sample64[i]);
  }

  return outsample;
}

/**
 * Check for opcodes that have a timer in data field.
 *
 * @param opcode  The opcode in question
 *
 * @return        Returns true if the provided opcode corresponds to samples
 *                  that should have the clock rate in the data field, false
 *                  otherwise.
 */
static inline bool
isOpcodeWithClockRate(module_t module, opcode_t opcode)
{
  return (module == VPROF_MODULE_ID) && ((opcode == VPROF_INIT) || (opcode == VPROF_FIN));
}

/**
 * Read a portion of a file an copy it into buf.
 *
 * @param fd      The file descriptor of an open file.
 * @param buf     A buffer with space allocated to hold upto nbytes.
 * @param nbytes  The number of bytes to read.
 * @param offset  The offset into the file at which to start the read.
 *
 * @return Returns number of bytes read on success or a negative value if there is an error.
 */
static ssize_t
visRead(int fd, void *buf, size_t nbytes, off_t offset)
{
  int64_t  toread_byte_count = nbytes;
  uint8_t *toread_buf        = (uint8_t *)buf;
  off_t    toread_offset     = offset;
  ssize_t  total_bytes_read  = 0;

#define MAX_RDWR_RETRIES 3
  int save_errno = 0;
  int nretry;
  for (nretry = 0; nretry < MAX_RDWR_RETRIES; ++nretry) {
    ssize_t nbytes_read = pread(fd, toread_buf, toread_byte_count, toread_offset);
    total_bytes_read += nbytes_read;

    if (nbytes_read < 0) {
      save_errno = errno;
      printf("ERROR: pread() failed in %s (%s)\n", __func__, strerror(save_errno));
      if (save_errno == EBADF || save_errno == EFAULT || save_errno == EINVAL ||
          save_errno == EISDIR) {
        printf("ERROR: Unrecoverable error in %s\n", __func__);
        errno = save_errno;
        return -3;
      }
    }
    else {
      // Valid pread(), but maybe partial read
      toread_byte_count -= nbytes_read;
      toread_buf += nbytes_read;
      toread_offset += nbytes_read;

      if (0 == toread_byte_count) {
        break;  // SUCCESS
      }
      else if (0 < toread_byte_count) {
        // Partial read, but no need to report
        // printf("%s partial read %ld of %ld bytes remain\n", __func__, toread_byte_count, nbytes);
      }
      else {
        printf("ERROR: %s toread_byte_count (%ld) < 0\n", __func__, toread_byte_count);
        errno = save_errno;
        return -2;
      }
    }
  }

  if (0 != toread_byte_count) {
    printf("ERROR: pread failed after %d retries with %ld of %ld bytes remaining\n", nretry,
           toread_byte_count, nbytes);
    errno = save_errno;
    return -1;
  }

  return total_bytes_read;
}

/**
 * Load data from a binary data file.
 *
 * @param fname     Name of data file
 * @param raw_data  Location to put the data
 * @param max_size  Number of bytes to read and amount of space available in "raw_data"
 *
 * @return int64_t  Number of bytes read from fname or a negative error code.
 */
static int64_t
loadRawData(char *fname, uint8_t *raw_data, int64_t max_size)
{
  int fd = open(fname, O_RDONLY);
  if (fd < 0) {
    fprintf(stderr, "ERROR: Failed to open file %s in %s\n", fname, __func__);
    return fd;
  }

  int64_t ret = visRead(fd, raw_data, max_size, 0);
  if (ret != max_size) { fprintf(stderr, "ERROR: Failed in %s on file %s\n", __func__, fname); }
  close(fd);
  return (int64_t)ret;
}

/**
 * Scan the entire file for information about the run (and length of file)
 *
 * @param fname   Filename of a data file
 *
 * @return scan_t  struct initialized with -1 for last_fin_stop and clock_rate of 1e6
 *                  if last_fin_stop = -1, then there was no FIN (so don't interpolate)
 */
static scan_t
scanRawData(char *fname)
{
  int fd = open(fname, O_RDONLY);

  struct stat statbuf;
  int         stat_ret = stat(fname, &statbuf);

  if (stat_ret < 0) {
    fprintf(stderr, "ERROR: Failed to stat %s in %s (%s)\n", fname, __func__, strerror(errno));
    exit(1);
  }
  size_t fsize = statbuf.st_size;

  if (fd < 0) {
    fprintf(stderr, "ERROR: Failed to open %s in %s (%s)\n", fname, __func__, strerror(errno));
    exit(1);
  }

  int64_t item_cnt = 0;
  int64_t size     = 0;
  int64_t len      = 0;

  uint8_t    chunk[CHUNK_NITEMS * sizeof(profile_t)] = { 0 };
  profile_t *items                                   = (profile_t *)chunk;
  scan_t     scan                                    = {
                                           .nitems          = 0,
                                           .first_init_stop = 0,
                                           .last_init_stop  = 0,
                                           .first_fin_stop  = -1,
                                           .last_fin_stop   = -1,
                                           .clock_rate      = 1e9  // 1e9 default clock rate
  };

  bool  first_init = true;
  bool  first_fin  = true;
  bool  first      = true;
  off_t offset     = 0;

  while (1) {
    unsigned toread = MIN(fsize - offset, (unsigned)sizeof(profile_t) * (unsigned)CHUNK_NITEMS);
    size            = visRead(fd, chunk, toread, offset);

    if (size < 0) {
      fprintf(stderr, "Error loading file (%ld : %s)\n", size, strerror(errno));
      exit(1);
    }

    offset += size;

    len = size / sizeof(profile_t);
    item_cnt += len;
    if (0 == len) break;

    // Initialize last_init_stop to first sample stop in case we never see an INIT opcode
    if (first && (len > 0)) {
      first               = false;
      items[0]            = swap_bytes ? swapProfileBytes(&items[0]) : items[0];
      scan.last_init_stop = items[0].stop;
    }

    int64_t i = 0;
    for (i = 0; i < len; ++i) {
      items[i]        = swap_bytes ? swapProfileBytes(&items[i]) : items[i];
      module_t module = getModule(items[i]);
      opcode_t opcode = getOpcode(items[i]);

      if (isOpcodeWithClockRate(module, opcode)) { scan.clock_rate = items[i].data; }
      if (isInitOpcode(module, opcode)) {
        scan.last_init_stop = items[i].stop;
        if (first_init) {
          scan.first_init_stop = scan.last_init_stop;
          first_init           = false;
        }
      }
      if (isFinOpcode(module, opcode)) {
        scan.last_fin_stop = items[i].stop;
        if (first_fin) {
          scan.first_fin_stop = scan.last_fin_stop;
          first_fin           = false;
        }
      }
    }
  }

  close(fd);

  scan.nitems = item_cnt;
  return scan;
}

/**
 * Use info gathered from an initial scan of the data to interpolate
 * data points.
 *
 * @param scan         A scan_t struct with values populated from an initial
 *                       scan of the PE data (including nitems)
 * @param pe_data      Pointer to profile data for a single PE (scan.nitems long)
 * @param limits       Struct to be populated with mins and maxes
 * @param duration     The raw delta time elapsed for the reference PE (e.g., PE 0)
 * @param nsamples     Number of valid samples in pe_data
 * @param interpolate  Boolean to enable or disable interpolation of samples to account for
 *                        variation in the PE clocks
 */
static void
interpolateTimesAndSetLimits(scan_t scan, profile_t *pe_data, limits_t *limits, int64_t duration,
                             int64_t nsamples, bool interpolate)
{
  // Set 0 to end of last init or 1st sample if no init (see scanRawData())
  int64_t sync        = scan.last_init_stop;
  int64_t dt          = scan.last_fin_stop - scan.last_init_stop;
  double  clock_ratio = (double)TIME_RESOLUTION / (double)scan.clock_rate;

  // If last_fin_stop was not set, then don't interpolate.
  if (!interpolate || (scan.last_fin_stop < 0)) {
    duration = 1;
    dt       = 1;
  }

  // Process the data...
  int64_t j;

  for (j = 0; j < nsamples; ++j) {
    pe_data[j].start =
        clock_ratio * (int64_t)((double)duration * (double)(pe_data[j].start - sync) / (double)dt);
    pe_data[j].stop =
        clock_ratio * (int64_t)((double)duration * (double)(pe_data[j].stop - sync) / (double)dt);

    if ((limits->max_time < (double)pe_data[j].stop)) limits->max_time = (double)pe_data[j].stop;
    if ((limits->min_time > (double)pe_data[j].start)) limits->min_time = (double)pe_data[j].start;

    uint16_t tid = (int64_t)getThreadID(pe_data[j]);

    limits->max_tid = MAX(limits->max_tid, tid);

    if (tid > MAX_THREAD_ID) {
      printf(
          "ERROR: Visualizer only supports thread id up to %d (found %d). Some data may be "
          "incorrect.\n",
          MAX_THREAD_ID, tid);
      continue;
    }

    uint8_t module        = getModule(pe_data[j]);
    uint8_t opcode        = getOpcode(pe_data[j]);
    int64_t module_opcode = ((int64_t)module << 8) + getOpcode(pe_data[j]);

    if (module_opcode >= PROFILE_NUM_OPCODES) { continue; }

    SET_ID_BIT(limits->thread_masks[module_opcode], tid);

    if (limits->max_pe < pe_data[j].other_pe) limits->max_pe = pe_data[j].other_pe;
    if (module_opcode < limits->min_opcode) limits->min_opcode = module_opcode;
    if (module_opcode > limits->max_opcode) limits->max_opcode = module_opcode;

    uint32_t class                 = PROF_OP_CLASS(module, opcode);
    uint32_t module_class          = ((uint32_t)module << 4) + class;
    limits->min_data[module_class] = MIN(pe_data[j].data, limits->min_data[module_class]);
    limits->max_data[module_class] = MAX(pe_data[j].data, limits->max_data[module_class]);
    limits->min_opcode_data[module_opcode] =
        MIN(pe_data[j].data, limits->min_opcode_data[module_opcode]);
    limits->max_opcode_data[module_opcode] =
        MAX(pe_data[j].data, limits->max_opcode_data[module_opcode]);
    limits->opcode_present[module_opcode] = 1;
  }

  if (limits->min_p2p > limits->max_p2p) limits->min_p2p = 0;
  if (limits->max_p2p == 0) limits->max_p2p = 1;
}

/**
 * Assume node->name has been allocated to handle MAX_NODE_NAME_LEN characters
 *
 * We are assuming that the filename has been created like this:
 *  sprintf(fname, "%s/%d.%s", dir_path, pe_num, hostname);
 * and we want to extract the hostname and PE number.
 *
 * @param node   the node struct to be filled with a name from fname
 * @param fname  name of the file
 *
 * @return Returns the PE number of the filename.
 */
static int64_t
getPEAndSetNodeName(node_t *node, char *fname)
{
  char *basec = strdup(fname);
  char *basen = basename(basec);

  int64_t pe = parsePE(basen);
  if (pe < 0) {
    fprintf(stderr, "ERROR: Invalid filename %s\n", fname);
    exit(1);
  }

  int64_t len = strlen(basen);
  int64_t i, j, k;
  int64_t dotloc    = len;
  bool    firstdot  = false;
  bool    seconddot = false;
  for (i = 0; i < len; ++i) {
    if (!firstdot) {
      if (basen[i] == '.') {
        firstdot = true;
        dotloc   = i;
      }
      continue;
    }
    else if (!seconddot) {
      if (basen[i] == '.') {
        seconddot = true;
        break;
      }
    }
  }
  // i is location of second dot or end of len
  for (k = 0, j = dotloc + 1; j < i; ++j, ++k) {
    if (k >= MAX_NODE_NAME_LEN - 1)  // leave \0 character
      break;
    node->name[k] = basen[j];
  }
  node->name[k] = 0;

  free(basec);
  return pe;
}

// Internally public

/**
 * Loom parallel function to scan and load files in the filelist.
 *
 * @param data          Pointer to the (unallocated) PE data arrays
 * @param filelist      A sorted array of file_t structs (one struct for each
 *                        data file in the data directory)
 * @param node_map      An array of node_t structs with space for name allocated
 *                        (MAX_NODE_NAME_LEN bytes)
 * @param pe_map        An array of the absolute PE index for each PE
 * @param pe_nsamples   An array of valid samples counts in each array of data
 * @param limits        Struct to populate with mins and maxes gathered from scanning the data
 * @param npes          The number of PEs to be loaded into memory
 * @param pe_stride     The stride to step through filelist
 * @param sample_limit  The max number of samples to load from a single PE
 * @param sample_offset The index of the first sample to load for each PE
 * @param interpolate   Boolean to enable or disable interpolation of samples to account for
 *                        variation in the PE clocks
 */
void
ScanFilesAndLoadData(profile_t **data, file_t *filelist, node_t *node_map, int64_t *pe_map,
                     int64_t *pe_nsamples, limits_t *limits, int64_t npes, int64_t pe_stride,
                     int64_t sample_limit, int64_t sample_offset, bool interpolate)
{
  int64_t  cnt       = 0;
  int64_t  my_max    = 1;  // Thread's max number of items
  bounds_t pe_bounds = getLoomBounds(0, npes);

  profile_t *raw_data = (profile_t *)malloc(sizeof(profile_t));

  if (NULL == raw_data) {
    fprintf(stderr, "ERROR: Failed to allocate raw_data\n");
    exit(1);
  }

  // Initialize each thread to limits already computed (possibly from other directories)
  limits_t *my_limits = calloc(1, sizeof(*my_limits));
  if (NULL == my_limits) {
    fprintf(stderr, "ERROR: Failed to allocate my_limits\n");
    exit(1);
  }
  memcpy(my_limits, limits, sizeof(*my_limits));

  for (int64_t i = 0; i < NUM_OPCODE_CLASSES; i++) {
    my_limits->min_data[i] = (UINT64_C(1) << 63) - 1;
    my_limits->max_data[i] = 0;
  }
  for (int64_t i = 0; i < PROFILE_NUM_OPCODES; i++) {
    my_limits->min_opcode_data[i] = (UINT64_C(1) << 63) - 1;
    my_limits->max_opcode_data[i] = 0;
    my_limits->opcode_present[i]  = 0;
  }
  Loom_Barrier();

  int64_t duration = 0;
  int64_t pe_ind   = 0;
  int64_t report   = 1;

  int64_t my_total_init_delta = 0;
  int64_t my_total_fin_delta  = 0;
  int64_t my_max_init_delta   = 0;
  int64_t my_min_init_delta   = (UINT64_C(1) << 63) - 1;
  int64_t my_max_fin_delta    = 0;
  int64_t my_min_fin_delta    = (UINT64_C(1) << 63) - 1;

  // Use the clock from the first file in directory as
  // time base for the interpolation
  if (loom_thread_id() == 0) {
    scan_t scan = scanRawData(filelist[0].name);
    duration    = scan.last_fin_stop - scan.last_init_stop;
  }
  Loom_Broadcast(0, sizeof(int64_t), (void *)(&duration));

  // Handle module list
  if (loom_thread_id() == 0) {
    memset(module_id_mask, 0xff, sizeof(module_id_mask));

    char *val = NULL;
    if ((val = getenv("VPROF_DISABLE_MODULE")) != NULL) {
      if (0 == loom_thread_id()) {
        printf(
            "WARNING: Disabling data loading for modules : %s (unset VPROF_DISABLE_MODULE to load "
            "all "
            "data)\n",
            val);
      }
      char *ptr, delim[] = " ,\t\n";

      // we interpret a string of the form 0,2-5,9,12-20,...
      ptr = strtok(val, delim);
      while (NULL != ptr) {
        int module0, module1, stride, n;
        if (1 == sscanf(ptr, "%d%n", &module0, &n)) {
          module0 = MAX(module0, 0);
          module1 = module0;
          stride  = 1;
          ptr += n;
          if (2 == sscanf(ptr, "-%d:%d", &module1, &stride)) {
            // require non-negative stride
            stride = MAX(stride, 1);
          }
          else if (1 == sscanf(ptr, "-%d", &module1)) {
            stride = 1;
          }
          if (module0 <= module1) {
            for (int mod = module0; mod <= MIN(255, module1); mod += stride) {
              UNSET_BIT(module_id_mask, mod);
            }
          }
          // get next token
          ptr = strtok(NULL, delim);
        }
      }
    }
  }
  Loom_Barrier();

  for (pe_ind = pe_bounds.start * pe_stride, cnt = pe_bounds.start; cnt < pe_bounds.stop;
       pe_ind += pe_stride, ++cnt) {
    pe_map[cnt] = getPEAndSetNodeName(&(node_map[cnt]), filelist[pe_ind].name);

    scan_t  scan   = scanRawData(filelist[pe_ind].name);
    int64_t nitems = scan.nitems;

    int64_t init_delta = scan.last_init_stop - scan.first_init_stop;
    int64_t fin_delta  = scan.last_fin_stop - scan.first_fin_stop;
    my_total_init_delta += init_delta;
    my_total_fin_delta += fin_delta;
    my_max_init_delta = MAX(my_max_init_delta, init_delta);
    my_min_init_delta = MIN(my_min_init_delta, init_delta);
    my_max_fin_delta  = MAX(my_max_fin_delta, fin_delta);
    my_min_fin_delta  = MIN(my_min_fin_delta, fin_delta);

    if ((int64_t)nitems > my_max) {
      my_max   = (int64_t)(nitems * 1.1);  // Extra 10% to avoid several reallocs
      raw_data = (profile_t *)realloc((void *)raw_data, my_max * sizeof(profile_t));
      if (NULL == raw_data) {
        fprintf(stderr, "ERROR: Failed to allocate raw_data\n");
        exit(1);
      }
    }

    int64_t to_read = (sample_limit == 0) ? nitems : sample_limit + sample_offset;
    if (to_read > 0) {
      // Set max items (for reading files) to at most sample_limit + sample_offset
      to_read = MIN(nitems, to_read);
    }

    // Load the data
    int64_t ret =
        loadRawData(filelist[pe_ind].name, (uint8_t *)raw_data, to_read * sizeof(profile_t));
    if (ret < 0) {
      fprintf(stderr, "ERROR: Failed in loadRawData() %ld\n", ret);
      exit(1);
    }

    if (ret != to_read * (int64_t)sizeof(profile_t)) {
      fprintf(stderr, "WARNING: Asked for %ld bytes, but only read %ld\n", to_read, ret);
    }

    // Filter data
    int64_t sample_cnt = 0;
    for (int64_t i = 0; i < to_read; ++i) {
      raw_data[i] = swap_bytes ? swapProfileBytes(&raw_data[i]) : raw_data[i];
      if (!GET_BIT(module_id_mask, getModule(raw_data[i]))) { continue; }
      raw_data[sample_cnt] = raw_data[i];
      sample_cnt++;
    }

    // Update after filtering
    nitems  = sample_cnt;
    to_read = (sample_limit == 0) ? nitems : sample_limit + sample_offset;

    // Point to valid region of raw_data (skipping items based on sample_offset)
    profile_t *rdata = ((profile_t *)raw_data) + MIN(nitems - 1, sample_offset);

    // Make space for samples
    pe_nsamples[cnt] = MIN(nitems, MAX(0L, to_read - sample_offset));

    // Allocate space for data for this PE
    data[cnt] = (profile_t *)malloc(sizeof(profile_t) * pe_nsamples[cnt]);
    if (NULL == data[cnt]) {
      fprintf(stderr, "\nERROR: Failed to allocate space for data[%ld] in %s\n", cnt, __func__);
      exit(1);
    }

    if (scan.last_fin_stop < 0) report = 0;

    // Process the data
    ms_sort_profile_t(rdata, pe_nsamples[cnt], 0, 0);
    memcpy(data[cnt], rdata, pe_nsamples[cnt] * sizeof(profile_t));
    interpolateTimesAndSetLimits(scan, data[cnt], my_limits, duration, pe_nsamples[cnt],
                                 interpolate);

    if (loom_thread_id() == 0) {
      printf("Loaded PE %ld from %s (%ld of %ld on thread 0)\r", pe_map[cnt], filelist[pe_ind].name,
             cnt + 1, pe_bounds.stop - pe_bounds.start);
      fflush(stdout);
    }
  }
  Loom_Barrier();

  limits->min_time   = Loom_Reduce_Floating(my_limits->min_time, LOOM_OP_MIN);
  limits->max_time   = Loom_Reduce_Floating(my_limits->max_time, LOOM_OP_MAX);
  limits->min_opcode = Loom_Reduce_Integer(my_limits->min_opcode, LOOM_OP_MIN);
  limits->max_opcode = Loom_Reduce_Integer(my_limits->max_opcode, LOOM_OP_MAX);
  limits->max_pe     = Loom_Reduce_Integer(my_limits->max_pe, LOOM_OP_MAX);
  limits->max_tid    = Loom_Reduce_Integer(my_limits->max_tid, LOOM_OP_MAX);

  for (int64_t i = 0; i < NUM_OPCODE_CLASSES; ++i) {
    limits->min_data[i] =
        Loom_Reduce_Integer(MIN(limits->min_data[i], my_limits->min_data[i]), LOOM_OP_MIN);
    limits->max_data[i] =
        Loom_Reduce_Integer(MAX(limits->max_data[i], my_limits->max_data[i]), LOOM_OP_MAX);
  }

  for (int64_t i = 0; i < PROFILE_NUM_OPCODES; ++i) {
    limits->opcode_present[i] = Loom_Reduce_Integer(
        MAX(limits->opcode_present[i], my_limits->opcode_present[i]), LOOM_OP_MAX);
    limits->min_opcode_data[i] = Loom_Reduce_Integer(
        MIN(limits->min_opcode_data[i], my_limits->min_opcode_data[i]), LOOM_OP_MIN);
    limits->max_opcode_data[i] = Loom_Reduce_Integer(
        MAX(limits->max_opcode_data[i], my_limits->max_opcode_data[i]), LOOM_OP_MAX);
  }

  int64_t mask_words = (limits->max_tid + 64) / 64;  // NOTE: max_tid could be 0, so we want to add
                                                     // 64 then divide by 64

  if (loom_thread_id() == 0) {
    // NOTE: Reset thread counts to 0 after each directory
    memset(limits->thread_counts, 0, sizeof(*limits->thread_counts) * PROFILE_NUM_OPCODES);
  }

  for (int64_t i = 0; i < PROFILE_NUM_OPCODES; ++i) {
    for (int64_t j = 0; j < mask_words; ++j) {
      limits->thread_masks[i][j] = Loom_Reduce_Integer(my_limits->thread_masks[i][j], LOOM_OP_OR);
      if (loom_thread_id() == 0) limits->thread_counts[i] += _popcnt(limits->thread_masks[i][j]);
    }
  }

  int64_t pe_cnt                = Loom_Reduce_Integer(cnt, LOOM_OP_MAX);
  int64_t global_max_init_delta = Loom_Reduce_Integer(my_max_init_delta, LOOM_OP_MAX);
  int64_t global_max_fin_delta  = Loom_Reduce_Integer(my_max_fin_delta, LOOM_OP_MAX);
  int64_t global_min_init_delta = Loom_Reduce_Integer(my_min_init_delta, LOOM_OP_MIN);
  int64_t global_min_fin_delta  = Loom_Reduce_Integer(my_min_fin_delta, LOOM_OP_MIN);
  double  global_avg_init_delta =
      Loom_Reduce_Integer(my_total_init_delta, LOOM_OP_ADD) / (double)pe_cnt;
  double global_avg_fin_delta =
      (double)Loom_Reduce_Integer(my_total_fin_delta, LOOM_OP_ADD) / (double)pe_cnt;

  int64_t global_report = Loom_Reduce_Integer(report, LOOM_OP_MIN);

  if (loom_thread_id() == 0) {
    printf("\n");
    if (global_report) {
      printf("Init delta times: (max,min,avg) = (%8g, %8g, %8g), max/avg %8g\n",
             (double)global_max_init_delta, (double)global_min_init_delta,
             (double)global_avg_init_delta, (double)global_max_init_delta / global_avg_init_delta);
      printf("Fin delta times:  (max,min,avg) = (%8g, %8g, %8g), max/avg %8g\n",
             (double)global_max_fin_delta, (double)global_min_fin_delta,
             (double)global_avg_fin_delta, (double)global_max_fin_delta / global_avg_fin_delta);
      fflush(stdout);
    }

    if ((global_max_init_delta / global_avg_init_delta > 2.0) ||
        (global_max_fin_delta / global_avg_fin_delta > 2.0))
      fprintf(stderr,
              "WARNING: PEs vary greatly in init and/or fin barrier times; you may want to check "
              "that out\n");
    uint64_t idx                  = 0;
    bool     first                = true;
    bool     new_module           = true;
    uint64_t within_module_offset = 0;
    for (int64_t i = 0; i < PROFILE_NUM_OPCODES; ++i) {
      if ((i & 0xff) == 0) {
        if ((i > 0) && (!first)) {
          // Extra space between modules
          idx = limits->max_opcode_offset + 7;
        }
        new_module = true;
      }
      if (limits->opcode_present[i]) {
        if (first) {
          limits->min_opcode_offset = idx;
          first                     = false;
        }
        if (new_module) {
          within_module_offset = i & 0xff;
          new_module           = false;
        }
        limits->opcode_offset[i] = idx + (i & 0xff) - within_module_offset;
        // record max opcode for vertical spacing
        limits->max_opcode_offset = limits->opcode_offset[i] + 1;
      }
    }
  }
  free(my_limits);
  free(raw_data);
}
