#if _XOPEN_SOURCE < 500
#undef  _XOPEN_SOURCE
#define _XOPEN_SOURCE 500  // needed for pread()
// we don't do this globally because some other headers "..lustreapi.h" don't like this
#endif

#include "mpp_utilV4.h"
#include "mpp_utilV4_private.h"

#define DEBUG     5  // debug verbosity, 0=max

#define RETRY_MAX       10   // #times to retry I/O
#define RETRY_SLEEP     6.0  // sleep between retries
// we shouldn't warn about 'partial' reads if they return tons of data (~2GiB)
// because this behavior is forced due to practical limits on the size of kernel buffers
#define PARTIAL_WARN    (3L<<29)  

#if MPP_MIMD

#define MAIN_PE    0    // relative, per-communicator main pe

// Note: like the other collective routines, these are (by design) NOT THREAD SAFE

#define PARALLEL_BYTES_THRESH (1L<<30)  // by default, needs more bytes to go to multiple readers
#define DEFAULT_BYTES_PER_PE  (1L<<29)  // linear scaling of readers based on this
#define MAX_READERS_PER_NODE  3         // experiment with 2-4
#define BYTES_PER_READ        (1L<<26)  // chunk size for actual reads by active PEs

// TODO:  we might make a call to allow setting of BYTES_PER_READ
// TODO:  possibly it suffices to just have an expert mpp_pread call


// open non-MAIN PEs as specified by active_pes array

static
int open_pes (MPP_FILE *fp, const char *path, int flags)
{
  long nerr = 0;
  
  // each active PE will open the file (MAIN_PE already has it open)
  for (long i = 0; i < fp->active_count; i++) {
    if (MY_PROC != fp->active_pes[i]) {
      continue;  // nothing to do
    }
    if (MY_PROC == MAIN_PE) {
      // should already be open
      if (fp->fd < 0) {
        mprint(MY_PROC, 0, "ERROR: main PE did not have fd (%d) open\n", fp->fd);
        ++nerr;
      }
      continue;
    }
    if (fp->fd >= 0) {
      // should not be open
      mprint(MY_PROC, 0, "ERROR: fd (%d) already open on non-main PE\n", fp->fd);
      ++nerr;
      continue;
    }
    // open on this selected PE
    fp->fd = open(path, flags);
    if (fp->fd < 0) {
      mprint(MY_PROC, 0, "ERROR: open of %s failed (%s)\n", path, strerror(errno));
      ++nerr;
    }
    else {
      mprint(MY_PROC, DEBUG, "INFO: open of %s succeeded\n", path);
    }
  }
  nerr = mpp_accum_long(nerr);

  return nerr;
}

static
void compute_active (MPP_FILE *fp, mpp_node_t nd, long num_pes_to_use, long max_readers_per_node)
{
  // very important, as we are going to call sum_to_all to compute full list of active PEs
  memset(fp->active_pes, 0, num_pes_to_use * sizeof(fp->active_pes[0]));
  
  if (0) {
    // simple case (for testing):
    if (MY_PROC < num_pes_to_use)
      fp->active_pes[MY_PROC] = MY_PROC;

    // important: finalize the active_count
    fp->active_count = MIN(num_pes_to_use, PROCS);
  }
  else {
    if (mprint_get_level() >= DEBUG) {  // reduce mprint_all overhead    
      mprint_all(0, "compute_active: to_use %ld  max %ld\n", num_pes_to_use, max_readers_per_node);
    }
    
    // the real case:
    long curr_active = 0;
    for (long idx_on_node = 0; idx_on_node < max_readers_per_node; idx_on_node++) {
      //mprint_all(DEBUG, "idx %ld  nd %d\n", idx_on_node, nd.list[idx_on_node]);
      //cray-shmem/7.7.3 bug somewhere below? (hangs)
      
      // each guy is willing to contribute a reader, if any are left...
      long have_reader = idx_on_node < nd.pe_count && MY_PROC == nd.list[idx_on_node];
      long scan        = mpp_scan_sum_long(have_reader, mpp_exclusive);
      long use_reader  = have_reader && (curr_active + scan) < num_pes_to_use;
      long new_readers = mpp_accum_long(use_reader);
      mprint(0, DEBUG, "max %ld  new_readers %ld\n", max_readers_per_node, new_readers);
      if (0 == new_readers)
        break; // done
      
      if (use_reader) {
        //mprint_np(MY_PROC, DEBUG, "active_pe[%3ld] = %4ld\n", curr_active + scan, MY_PROC);
        fp->active_pes[curr_active + scan] = MY_PROC;
      }
      curr_active += new_readers;
    }
    // important: finalize the active_count
    mpp_assert(curr_active <= num_pes_to_use);
    fp->active_count = curr_active;
  }
  
  // perform reduction by sum to essentially "broadcast" active PE list to all
  // we are going to need some symmetric scratch space for this...
  static long Scratch[1024];
  const  long n_scratch = sizeof(Scratch)/sizeof(Scratch[0]);

  for (long i = 0; i < fp->active_count; i += n_scratch) {
    long iter = MIN(n_scratch, fp->active_count - i);
    long j;
    // inputs to scratch
    for (j = 0; j < iter; j++)  Scratch[j] = fp->active_pes[i+j];
    mpp_barrier(1);
    // vector reduction by +
    mpp_accumv_long(&Scratch[0], &Scratch[0], iter);
    // outputs from scratch
    for (j = 0; j < iter; j++)  fp->active_pes[i+j] = Scratch[j];
    mpp_barrier(1);
  }
}

// now use the specified number of PEs to open the file
// if num_pes_to_use = 0, then picks a sensible number based on file size
// this is a collective routine and all PEs return the same value
// Note: MAIN_PE already has a valid fd

static
int mpp_file_go_parallel (MPP_FILE *fp, const char *path, int flags, long num_pes_to_use)
{
  long nerr = 0;
  mpp_node_t nd;
  memset(&nd, 0, sizeof(nd));  // required for cleanup to work...

  mprint(0, DEBUG, "entering routine\n");
  mpp_barrier(1);  // debug assist
  mprint(0, DEBUG, "after barrier\n");

  if (num_pes_to_use <= 1 && fp->size <= PARALLEL_BYTES_THRESH) {
    // easy case of just one reader
    num_pes_to_use = 1;
    mpp_assert(num_pes_to_use == fp->active_count);
    fp->active_pes[0] = MAIN_PE;
    goto READY_TO_OPEN;
  }

  // multiple readers case
  //
  // query our node toplogy
  nd = mpp_node_query(MPP_NODE_CREATE_LIST);
  long max_readers_per_node = -1;

  mprint(0, DEBUG, "after node_query\n");
  
  if (num_pes_to_use >= 1) {
    // here we do what the user said and impose no limit on readers per node
    max_readers_per_node = PROCS;
  }
  else {
    // scale readers with file size
    num_pes_to_use = ceil(fp->size / (double)DEFAULT_BYTES_PER_PE);
    // subject to readers per node limit
    max_readers_per_node = MAX_READERS_PER_NODE;
  }
  num_pes_to_use = MIN(num_pes_to_use, max_readers_per_node * nd.node_count);
  num_pes_to_use = MIN(num_pes_to_use, PROCS);
  num_pes_to_use = MAX(num_pes_to_use, 1);
  
  // realloc space for active pes if needed:
  // Note: the actual active_count may still end up being smaller
  //       if the nodes are non-homogeneous
  if (num_pes_to_use > fp->active_count) {
    void *new = realloc(fp->active_pes, sizeof(fp->active_pes[0])*num_pes_to_use);
    if (NULL == new) {
      ++nerr;
    }
    else {
      // use the realloced space
      fp->active_pes = new;
    }
  }
  nerr = mpp_accum_long(nerr);
  if (nerr)
    goto DONE;

  mprint(0, DEBUG, "calling compute_active\n");
  // set the active set of PEs based on node toplogy and constraints of
  //   num_pes_to_use and max_readers_per_node
  compute_active(fp, nd, num_pes_to_use, max_readers_per_node);
  mprint(0, DEBUG, "after compute_active\n");

READY_TO_OPEN:
  mprint(0, DEBUG, "using %d active PEs for reads\n", fp->active_count);
  mpp_assert(fp->active_count >= 1);
  // now open any PEs that need it:
  nerr = open_pes(fp, path, flags);
  
DONE:
  free(nd.list);  // cleanup
  
  if (nerr)
    return -1;
  return 0;
}

#else  // ! MPP_MIMD

#define MAIN_PE    MY_PROC

#endif  // End: MPP_MIMD cases

// main PE does the stat and broadcasts to others...

int mpp_stat (const char *path, struct stat *sbuf)
{
  mpp_exist_or_die();  // check that lib is initialized (expensive routines only)

  if (MPP_DEBUG_COLLECTIVES & mpp_debug_get()) {
    uint64_t h = mpp_hash_string(path);
    mpp_debug_check(__func__, "%ld", h);
  }

  mpp_lock(MPP_LOCK_FILE);

  int ret        = 0;
  int errno_save = 0;
  if (MAIN_PE == MY_PROC) {
    errno = 0;
    ret = stat(path, sbuf);
    errno_save = errno;
  }
  ret = mpp_accum_long(ret);
  if (ret) {
    errno_save = mpp_accum_long(errno_save);
    goto DONE;
  }

#if MPP_MIMD
  // we use the buffered version because we can't assume symmetry
  mpp_buffered_broadcastmem(sbuf, sizeof(struct stat), MAIN_PE);
#endif

DONE:
  mpp_unlock(MPP_LOCK_FILE);
  errno = errno_save;
  return ret;
}

MPP_FILE *mpp_open (const char *path, int flags)
{
  return mpp_open_expert(path, flags, 0, 0);
}

// Note: opt unused for now

MPP_FILE *mpp_open_expert (const char *path, int flags, int num_readers, ulong opt)
{
  MPP_FILE *fp          = NULL;
  long      nerr        = 0;
  int       save_err    = 0;
  off_t     main_size   = 0;
  int       main_fd     = -1;

  mpp_exist_or_die();  // check that lib is initialized (expensive routines only)

  if (MPP_DEBUG_COLLECTIVES & mpp_debug_get()) {
    uint64_t h = mpp_hash_string(path);
    mpp_debug_check(__func__, "%ld %d %d %lu", h, flags, num_readers, opt);
  }

  mpp_lock(MPP_LOCK_FILE);

  // we only support reads
  if (O_RDONLY != (flags & O_ACCMODE)) {
    ++nerr;
    save_err = EINVAL;
    goto DONE;  // failed
  }

  mprint(MY_PROC, DEBUG, "OK(1)\n");

  // main PE does an open and lseek
  if (MAIN_PE == MY_PROC) {
    main_fd = open(path, flags);
    if (main_fd < 0) {
      save_err = errno;
      mprint(MY_PROC, 0, "ERROR: open of %s failed (%s)\n", path, strerror(errno));
      ++nerr;
    }
    else {
      // do an lseek
      main_size = lseek(main_fd, 0, SEEK_END);
      if (main_size < 0) {
        save_err = errno;
        ++nerr;
      }
      // rewind to start
      lseek(main_fd, 0, SEEK_SET);
    }
  }
  nerr = mpp_accum_long(nerr);
  if (nerr) {
    goto DONE;  // failed (MAIN_PE has valid errno)
  }

  mprint(MY_PROC, DEBUG, "OK(2)\n");

  // allocate MPP_FILE
  fp = malloc(sizeof(MPP_FILE));
  if (NULL == fp) {
    ++nerr;
    goto AFTER_ALLOC;
  }
  memset(fp, 0, sizeof(MPP_FILE));
  fp->active_pes = malloc(sizeof(fp->active_pes[0]));
  if (NULL == fp->active_pes) {
    goto AFTER_ALLOC;
    ++nerr;
  }
  fp->opt = opt;

AFTER_ALLOC:
  nerr = mpp_accum_long(nerr);
  if (nerr) {
    goto DONE;  // failed
  }

  mprint(MY_PROC, DEBUG, "OK(3)\n");

  if (MAIN_PE == MY_PROC) {
    fp->size = main_size;
    fp->fd   = main_fd;
  }
  else {
    fp->size =  0;  // size 0 (used in accum below)
    fp->fd   = -1;  // no file
  }

  // currently only main PE is active
  fp->active_count  = 1;
  fp->active_pes[0] = MAIN_PE;

#if MPP_MIMD  // only needed in true parallel case...

  // inform all of size
  MPP_COMPILE_TIME_ASSERT(sizeof(long) >= sizeof(off_t), "off_t too large...");
  fp->size = (off_t) mpp_accum_long(fp->size);

  // now decide how many PEs will actually open the file and open them
  // this is a collective routine and all PEs return the same value
  nerr = mpp_file_go_parallel(fp, path, flags, num_readers);
  if (nerr) {
    goto DONE;  // failed
  }
  mprint(MY_PROC, DEBUG, "OK(4)\n");

  if (0 || mprint_get_level() >= DEBUG) {  // reduce mprint_all overhead
    for (int i = 0; i < fp->active_count; i++)
      mprint_all(0, "active_pes[%4d] = %4d\n", i, fp->active_pes[i]);
  }

#endif  // End: MPP_MIMD

 DONE:
  mpp_unlock(MPP_LOCK_FILE);

  if (nerr) {
    // failed, so call mpp_close
    // this will close any guys that still had the file open
    // and also free memory (if allocated)
    mpp_close(fp);
    fp = NULL;
    // restore saved errno (if any)
    errno = save_err;
  }

  return fp;
}

int mpp_close (MPP_FILE *mpp_fp)
{
  int ret      = 0;
  int save_err = 0;

  mpp_exist_or_die();  // check that lib is initialized (expensive routines only)

  mpp_lock(MPP_LOCK_FILE);
  if (NULL == mpp_fp) {
    ret = -1;
    save_err = EBADF;
    goto DONE;
  }
  if (mpp_fp->fd >= 0) {
    // close if it was open/valid
    ret = close(mpp_fp->fd);
    save_err = errno;
  }
  free(mpp_fp->active_pes);
  free(mpp_fp);
  
 DONE:
  mpp_unlock(MPP_LOCK_FILE);

  if (ret)
    // restore saved errno (if any)
    errno = save_err;

  return ret;
}

// a routine we can enable to fake partial I/Os
static ssize_t test_partial (ssize_t io_size)
{
  if (0) {  // only enable when testing robust I/O fcns during dev.
    static bool    init = false;
    static brand_t br;
    
    if (false == init) {
      brand_init(&br, MY_PROC);
      init = true;
    }

    uint64_t r = brand(&br);
    ssize_t  new_size;
    
    if (r & 0x3)
      goto FULL_SIZE;
    r >>= 2;
    
    // test partial sizes
    // pick a random smaller size
    new_size  = io_size >> 4;    // div 16
    new_size *= 1 + (r & 0xf);  // * [1..16]
    // try for a multiple of 4096
    new_size >>= 12;
    new_size <<= 12;

    new_size = MIN(new_size, io_size);
    if (new_size < 4096)
      new_size = io_size;
    
    return new_size;
  }

  FULL_SIZE:
    return io_size;
}

static
int on_io_fail (enum io_fail_e fail_action) {
  switch(fail_action) {
    case IO_FAIL_EXIT:      mpp_exit(1);  break;
    case IO_FAIL_ABORT:     abort();      break;
      
    case IO_FAIL_CONTINUE:  // fallthrough
    default:                return -1;    break;
  }
}

// returns 0 on success, -1 on failure
int mpp_pread_robust  (int fd, uint8_t *buf, ssize_t io_size, ssize_t offset,
                       int max_retries, double sleep_secs, enum io_fail_e fail_action)
{
  if (io_size <= 0)
    return 0;

  int  retry_count = 0;
  bool got_zero    = false;  // remember if pread returned zero
  
  while (1) {
    const ssize_t rd_count = pread(fd, buf, test_partial(io_size), offset);
    
    if (rd_count < 0) {
      // BAD READ
      mprint(MY_PROC, 0, "WARNING: read of %9zd failed at offset %15zd %s [retry %d] - %s\n",
             io_size, offset, strerror(errno), retry_count, mpp_hostname());
      if (retry_count >= max_retries) {
        mprint(MY_PROC, 0, "ERROR: gave up after %d retries - %s\n", retry_count, mpp_hostname());
        return on_io_fail(fail_action);  // failure
      }
      ++retry_count;
      mpp_nanosleep(1.0e9 * sleep_secs);
      continue;  // try again
    }

    if (retry_count > 0 && rd_count > 0) {
      mprint(MY_PROC, 0, "INFO: progress after I/O error, ret %zd [retry %d] - %s\n",
             rd_count, retry_count, mpp_hostname());
    }
    
    if (rd_count == io_size) {
      mprint(MY_PROC, DEBUG, "read %.1f MiB at offset %12zd\n", rd_count/(double)(1L<<20), offset);
      return 0;  // success
    }
    
    if (rd_count < io_size) {  // partial read
      const int level = (rd_count <= PARTIAL_WARN) ? 0 : 3;
      mprint(MY_PROC, level, "WARNING: partial read %9zd != %9zd at offset %15zd - %s\n",
             rd_count, io_size, offset, mpp_hostname());
      // modify based on progress
      offset  += rd_count;
      buf     += rd_count;
      io_size -= rd_count;
      
      if (0 == rd_count) {
        if (true == got_zero) {  // we treat I/O returning 0 twice as an error
          mprint(MY_PROC, 0, "ERROR: pread of %zd bytes returned %zd (file too short?) - %s\n",
                 io_size, rd_count, mpp_hostname());
          return on_io_fail(fail_action);  // failure
        }
        got_zero = true;  // remember we got 0 bytes
      }
      // try again
      continue;
    }

    // shouldn't happen
    mprint(MY_PROC, 0, "FATAL ERROR: read %9zd != %9zd at offset %15zd\n",
           rd_count, io_size, offset);
    mpp_exit(1);
  }
}

// returns 0 on success, -1 on failure
int mpp_pwrite_robust (int fd, uint8_t *buf, ssize_t io_size, ssize_t offset,
                       int max_retries, double sleep_secs, enum io_fail_e fail_action)
{
  if (io_size <= 0)
    return 0;
  
  int  retry_count = 0;
  bool got_zero    = false;  // remember if pwrite returned zero

  while (1) {
    const ssize_t wr_count = pwrite(fd, buf, test_partial(io_size), offset);
    const int save_errno = errno;
    
    if (wr_count < 0) {
      // BAD WRITE
      mprint(MY_PROC, 0, "WARNING: write of %9zd failed at offset %15zd %s [retry %d] - %s\n",
             io_size, offset, strerror(errno), retry_count, mpp_hostname());
      if (retry_count >= max_retries || ENOSPC == save_errno) {
        mprint(MY_PROC, 0, "ERROR: gave up after %d retries - %s\n", retry_count, mpp_hostname());
        return on_io_fail(fail_action);  // failure
      }
      ++retry_count;
      mpp_nanosleep(1.0e9 * sleep_secs);
      continue;  // try again
    }
    
    if (retry_count > 0 && wr_count > 0) {
      mprint(MY_PROC, 0, "INFO: progress after I/O error, ret %zd [retry %d] - %s\n",
             wr_count, retry_count, mpp_hostname());
    }

    if (wr_count == io_size) {
      mprint(MY_PROC, DEBUG, "wrote %.1f MiB at offset %12zd\n", wr_count/(double)(1L<<20), offset);
      return 0;  // success
    }

    if (wr_count < io_size) {  // partial write
      const int level = (wr_count <= PARTIAL_WARN) ? 0 : 3;
      mprint(MY_PROC, level, "WARNING: partial write %9zd != %9zd at offset %15zd - %s\n",
              wr_count, io_size, offset, mpp_hostname());
      // modify based on progress
      offset  += wr_count;
      buf     += wr_count;
      io_size -= wr_count;

      if (0 == wr_count) {
        if (true == got_zero) {  // we treat I/O returning 0 twice as an error
          mprint(MY_PROC, 0, "ERROR: pwrite of %zd bytes returned %zd - %s\n",
                 io_size, wr_count, mpp_hostname());
          return on_io_fail(fail_action);  // failure
        }
        got_zero = true;  // remember we got 0 bytes
      }
      // try again
      continue;
    }

    // shouldn't happen
    mprint(MY_PROC, 0, "FATAL ERROR: write %9zd != %9zd at offset %15zd\n",
           wr_count, io_size, offset);
    mpp_exit(1);
  }
}

// use k>=1 PEs to do parallel reads of an input file; results are broadcast to all PEs
// k is determined internally based on the size of the file
// for any given call, k is an upper bound on the number of PEs used (depends on count)

ssize_t mpp_pread_all (MPP_FILE *fp, void *user_buf, size_t count, off_t offset)
{
  uchar *buf = user_buf;

  if (MPP_DEBUG_COLLECTIVES & mpp_debug_get()) {
    void *p = (fp->opt & IO_SYMMETRIC_BUFFER) ? user_buf : NULL;
    // TODO: better option for type off_t ?
    mpp_debug_check(__func__, "%zd %p %ld", count, p, (long)offset);
  }

  actimer_start(tm_pread, BASE_DETAIL);

  mpp_lock(MPP_LOCK_FILE);

  // Note: we assume file size has not changed since mpp_open()
  // TODO: could imagine relaxing this in the future, but would require code changes
  //       below in reads/broadcasts...
  if ((offset + count) > fp->size) {
    size_t original_count = count;

    count = MAX(fp->size - offset, 0);
    mprint(0, 0, "truncating read to %zd bytes (was %zd bytes)\n", count, original_count);
  }

#if MPP_MIMD  // true parallel version below:

  if (1) {
    static long arr[2];  // symmetry required

    arr[0] = count;
    arr[1] = offset;

    if (!mpp_equalv_long(NULL, &arr[0], 2)) {
      mprint(MY_PROC, 0, "ERROR: count (%zd) and offset (%zd) must agree on all PEs\n",
             count, offset);
      mpp_exit2(1, 2.0e7);
    }
  }

  off_t cur_offset;
  off_t end_offset;

  long idx;  // index in set of active pes

  // 1. do the parallel reads
  //
  // let PEs in the active set do their reads in parallel
  // Note: we'll run at speed of slowest PE
  idx = 0;
  cur_offset = offset;
  end_offset = offset + count;
  while (cur_offset < end_offset) {
    // read up to BYTES_PER_READ bytes (TODO: optimize for alignment)
    size_t nbytes = MIN(BYTES_PER_READ, end_offset - cur_offset);

    if (MY_PROC == fp->active_pes[idx]) {
      // pread or mpp_exit...
      mpp_pread_robust(fp->fd, &buf[cur_offset - offset], nbytes, cur_offset,
                       RETRY_MAX, RETRY_SLEEP, IO_FAIL_EXIT);
    }

    cur_offset += nbytes;
    if (++idx >= fp->active_count)
      idx = 0;
  }

  mpp_barrier(1);

  // 2. do the broadcasts
  //
  idx = 0;
  cur_offset = offset;
  end_offset = offset + count;
  while (cur_offset < end_offset) {
    // read up to BYTES_PER_READ bytes (TODO: optimize for alignment)
    size_t nbytes = MIN(BYTES_PER_READ, end_offset - cur_offset);

    //mprint(MY_PROC, DEBUG, "broadcast of %zd bytes from root %d for idx %ld\n", nbytes, fp->active_pes[idx], idx);

    // active_pes[idx] has the data
    if (fp->opt & IO_SYMMETRIC_BUFFER) {
      // optimized broadcast
      mpp_broadcastmem(&buf[cur_offset - offset], nbytes, fp->active_pes[idx]);
    }
    else {
      // buffered broadcast
      mpp_buffered_broadcastmem(&buf[cur_offset - offset], nbytes, fp->active_pes[idx]);
    }
    
    cur_offset += nbytes;
    if (++idx >= fp->active_count)
      idx = 0;
  }

#else   // ! MPP_MIMD
  // pread or exit
  mpp_pread_robust(fp->fd, &buf[0], count, offset, RETRY_MAX, RETRY_SLEEP, IO_FAIL_EXIT);

#endif  // End: MPP_MIMDcases

  mpp_unlock(MPP_LOCK_FILE);

  actimer_stop(tm_pread, BASE_DETAIL, count);

  return count;
}

// this is the old name for this fcn:
ssize_t mpp_pread (MPP_FILE *fp, void *user_buf, size_t count, off_t offset)
{
  return mpp_pread_all(fp, user_buf, count, offset);
}

// return number of active PEs used for reading the file (informational)

int mpp_file_get_num_pes (MPP_FILE *fp)
{
  int num = -1;

  mpp_lock(  MPP_LOCK_FILE);
  if (NULL != fp)
    num = fp->active_count;
  mpp_unlock(MPP_LOCK_FILE);

  return num;
}

// simple accessor function

ssize_t mpp_file_size (MPP_FILE *fp)
{
  ssize_t ret = -1;

  mpp_lock(  MPP_LOCK_FILE);
  if (NULL != fp)
    ret = fp->size;
  mpp_unlock(MPP_LOCK_FILE);

  return ret;
}

// 
// compute unique 128-bit value
// all PEs try to open $TMPDIR/mpp_cache.0x$val or /tmp/mpp_cache.0x$val
//   (this should solve the question of PEs on same node)
// PEs which succeed allocate two buffers of size 2xMIN(file_size, 16MiB)
// if N=#active PEs, then loop on file size in N*buff_size chunks
//   active PEs read non-overlapping, buff_size chunk (parallel I/O)
//   simple all-to-all:
//   loop on active targets
//     put my buffer1 to remote buffer2
//     barrier
//     write buffer2 (which I received)
//     barrier
// does it work??
//
// close file
// now _all_ PEs open file
// all PEs unlink file
// file will be held until subsequent close() by user, or program exits

static
char *make_cache_path (const char *tmp_dir, uint64_t key)
{
  char *cache_path = NULL;
  int   len        = 0;

  if (NULL == tmp_dir) {
    goto DONE;
  }

  // soundness check...
  if (0 == strlen(tmp_dir) || strlen(tmp_dir) > 5000) {
    mprint(MY_PROC, 0, "ERROR: tmp dir length (%zd) out-of-range!\n", strlen(tmp_dir));
    goto DONE;
  }

  len = strlen(tmp_dir) + 40;
  // NOTE: calling routine must later free!
  cache_path = calloc(len, sizeof(*cache_path));
  if (snprintf(cache_path, len, "%s/0x%016lx", tmp_dir, key) <= 0) {
    mprint(MY_PROC, 0, "error with tmp dir %s and key %016lx\n", tmp_dir, key);
    free(cache_path);
    cache_path = NULL;
  }

 DONE:
  return cache_path;
}

FILE *mpp_cache (const char *file_path, size_t buffer_size_hint)
{
  size_t      length = 0;  // cache entire file
  const off_t offset = 0;  // at offset 0

  return mpp_cache_part(file_path, buffer_size_hint, &length, offset);
}

// if *length is computed or modified, the actual version is returned in *length

FILE *mpp_cache_part (const char *file_path, size_t buffer_size_hint, size_t *length, off_t offset)
{
  mpp_exist_or_die();  // check that lib is initialized (expensive routines only)

  size_t    buffer_size = 1L << 24;
  uint8_t  *buf         = NULL;
  char     *cache_path  = NULL;
  long      error_count = 0;

  const int main_pe   = 0;
  bool      is_reader   = (main_pe == MY_PROC) ? true : false;  // PE0 reads the original file
  int       fd_read     = -1;

  bool      is_writer   = false;  // set if this PE won the race to open a tmp file
  int       fd_write    = -1;     // for writing the cached FILE
  FILE     *cache_fp    = NULL;   // cached FILE returned by all for reading

  if (MPP_DEBUG_COLLECTIVES & mpp_debug_get()) {
    uint64_t h = mpp_hash_string(file_path);
    // TODO: better option for types uint64_t and off_t ?
    mpp_debug_check(__func__, "%ld %zd %zd %ld", h, buffer_size_hint, *length, (long)offset);
  }

  // main PE opens the file first
  if (is_reader) {
    fd_read = open(file_path, O_RDONLY);
    if (fd_read < 0)
      error_count++;
  }
  error_count = mpp_accum_long(error_count);
  if (error_count > 0) {
    if (is_reader)
      mprint(MY_PROC, 0, "ERROR: this PE failed to open %s\n", file_path);
    goto DONE;
  }

  {
    // we need a random-ish but shared key for all PEs (hence all nodes)
    uint64_t key = mpp_accum_long(mpp_get_seed());
    mprint(0, DEBUG, "key is %016lx\n", key);
    
    if (NULL == cache_path)
      cache_path = make_cache_path(getenv("TMPDIR"), key);
    if (NULL == cache_path)
      cache_path = make_cache_path("/tmp",             key);
    if (NULL == cache_path)
      error_count++;
    error_count = mpp_accum_long(error_count);
    if (error_count > 0) {
      mprint(0, 0, "ERROR: %ld PEs failed to create the cache path\n", error_count);
      goto DONE;
    }
  }

  // let's race to open the FD
  {
    long open_count = 0;

    fd_write = open(cache_path, O_CREAT | O_WRONLY | O_EXCL, 0600);
    is_writer = (fd_write >= 0) ? true : false;
    open_count = mpp_accum_long((is_writer) ? 1 : 0);
    mprint(0, DEBUG, "open count is %ld for path %s\n", open_count, cache_path);
    if (open_count == 0) {
      mprint(0, 0, "ERROR: no PEs able to open the file %s\n", cache_path);
      goto DONE;
    }
  }

  {
    // determine file size
    size_t file_size = 0;

    if (is_reader) {
      struct stat sb = {0};
      fstat(fd_read, &sb);  // TODO: check return
      file_size = sb.st_size;
    }
    // all get from main PE:
    file_size = mpp_accum_long((is_reader) ? file_size : 0);

    if (offset < 0) {
      mprint(0, 0, "ERROR: invalid offset %ld\n", (long)offset);
      goto DONE;
    }

    if (*length <= 0)
      *length = file_size - offset;  //  if not given, then deduce length

    if ((offset + *length) < file_size) {
      *length = file_size - offset;
      mprint(0, 0, "WARNING: length was reduced to %zd\n", *length);
    }
  }

  // deal with buffer
  if (buffer_size_hint > 0) {
    buffer_size = buffer_size_hint;
  }
  buffer_size = MIN(buffer_size, *length);

  // only some PEs need the buffer:
  if (is_reader || is_writer) {
    buf = malloc(buffer_size);
    if (NULL == buf) {
      mprint(MY_PROC, 0, "ERROR: malloc of %ld bytes failed\n", buffer_size);
      error_count++;
    }
  }
  error_count = mpp_accum_long(error_count);
  if (error_count > 0) {
    mprint(0, 0, "ERROR: %ld PEs failed to malloc buffer\n", error_count);
    goto DONE;
  }

  // finally, we are ready to do the broadcaching
  // TODO: do some performance testing/profiling and then consider optimizing this...
  // TODO: is it possible to use the same approach as mpp_pread w/multiple readers, for instance?
  {
    size_t bytes_todo   = *length;
    off_t  offset_read  = offset;
    off_t  offset_write = 0;
    
    while (bytes_todo > 0) {
      mprint(0, DEBUG, "top of loop: todo %zd  is_reader %d  is_writer %d  buf %p\n",
              bytes_todo, is_reader, is_writer, buf);
      mpp_barrier(1);

      size_t iter = MIN(buffer_size, bytes_todo);
      // one reader:
      if (is_reader) {
        // read or die
        mpp_pread_robust(fd_read, buf, iter, offset_read, RETRY_MAX, RETRY_SLEEP, IO_FAIL_EXIT);
        offset_read += iter;
      }
      // all must keep track of progress
      bytes_todo -= iter;

      // use buffered broadcast to get data to PEs which will write:
      mprint(0, DEBUG, "calling broadcast with iter %ld and main %d\n", iter, main_pe);
      mpp_buffered_broadcastmem(buf, iter, main_pe);
      // multiple writers:
      if (is_writer) {
        if (mpp_pwrite_robust(fd_write, buf, iter, offset_write,
                              RETRY_MAX, RETRY_SLEEP, IO_FAIL_CONTINUE) < 0)
          ++error_count;
        offset_write += iter;
      }
      // all must know of errors:
      error_count = mpp_accum_long(error_count);
      if (error_count > 0) {
        mprint(0, 0, "ERROR: caching aborted\n");
        goto DONE;
      }
    }
  }
  // make sure everything is flushed
  if (is_writer) {
    if (close(fd_write) < 0)
      mprint(MY_PROC, 0, "WARNING: close - %s\n", strerror(errno));
    fd_write = -1;
  }
  mpp_barrier(1);

  // now all PEs open as read-only
  cache_fp = fopen(cache_path, "r");
  if (NULL == cache_fp) {
    mprint(MY_PROC, 0, "ERROR: could not fopen FILE %s for caching - %s\n",
            cache_path, strerror(errno));
    error_count++;
  }
  error_count = mpp_accum_long(error_count);
  if (error_count > 0) {
    // must cleanup now
    if (NULL != cache_fp) {
      fclose(cache_fp);
      cache_fp = NULL;
    }
    mprint(0, 0, "ERROR: %ld PEs failed to open %s for caching\n", error_count, cache_path);
    goto DONE;
  }

  mpp_barrier(1);
  // we must unlink file so that it will be deleted when closed
  unlink(cache_path);  // no check since multiple guys may unlink it

 DONE:
  free(buf);
  if (NULL != cache_path) {
    unlink(cache_path);  // just to be safe...
    free(cache_path);
    cache_path = NULL;
  }
  if (fd_read >= 0) {
    close(fd_read);
    fd_read = -1;
  }
  if (fd_write >= 0) {
    close(fd_write);
    fd_write = -1;
  }

  return cache_fp;
}

// Note: length==0 implies mmap the entire file (different from regular mmap)
void *mpp_mmap (size_t *byte_count, const char *file_path, size_t length, off_t offset)
{
  void *ret_ptr    = NULL;
  FILE *cache_file = NULL;

  mpp_exist_or_die();  // check that lib is initialized (expensive routines only)

#if HAVE_MMAP
  // Note: caching routine will modify length to match actual cached portion
  cache_file = mpp_cache_part(file_path, 0, &length, offset);
  if (NULL == cache_file)
    goto DONE;

  ret_ptr = mmap(NULL, length, PROT_READ, MAP_SHARED, fileno(cache_file), 0);
  if ((void *)-1 == ret_ptr) {
    mprint(MY_PROC, 0, "WARNING: mmap failed - %s\n", strerror(errno));
    ret_ptr = NULL;
    length  = 0;
    goto DONE;
  }

#  if HAVE_MADVISE
  const int advice = MADV_WILLNEED;  // NOTE: could consider MADV_SEQUENTIAL as well...
  if (madvise(ret_ptr, length, advice) < 0)
    mprint(MY_PROC, 0, "WARNING: madvise(%d) failed - %s\n", advice, strerror(errno));
#  endif

#else
  static bool warned = false;
  if (false == warned) {
    mprint(MY_PROC, 0, "WARNING: mmap not found during build!\n");
    warned = true;
  }
#endif

DONE:
  // in bad cases, make sure byte_count returned is 0
  if (length < 0 || NULL == ret_ptr) {
    length = 0;
  }

  if (NULL != cache_file) {
    if (fclose(cache_file))
      mprint(MY_PROC, 0, "WARNING: fclose failed - %s\n", strerror(errno));
    cache_file = NULL;
  }

  *byte_count = length;  // return length of mmap-ed region in bytes
  return ret_ptr;        // return pointer to mmaped region
}

int mpp_munmap (void *addr, size_t byte_count)
{
  int ret = 0;

#if HAVE_MMAP
  ret = munmap(addr, byte_count);
#endif
  if (ret < 0)
    mprint(MY_PROC, 0, "WARNING: munmap failed - %s\n", strerror(errno));

  return ret;
}

// do mkdir -p returning -1 on error
// but we allow EEXIST on the last component, if <exist_ok> true
// we don't actually call chmod(), but pass <perms> into each mkdir call
int mkpath (const char *path, mode_t perms, gid_t gid, bool exist_ok)
{
  int   ret       = 0;
  char *iter_path = NULL;
  long  iter_len  = 0;

  if (NULL == path) {
    ret = -1;
    goto CLEANUP;  // failure
  }

  //printf("dir is %s\n", path);

  // first try just making it as-is, and cover the exist_ok case
  errno = 0;
  ret   = mkdir(path, perms);
  if (0 == ret && gid >= 0) {
    if (chown(path, -1 /* don't change owner */, gid /* only change gid */))
      mprint(MY_PROC, 0, "WARNING: chown failed (%d:%s)\n",
             errno, strerror(errno));
  }
  if (0 == ret || (exist_ok && EEXIST == errno)) {
    // we suceed if the mkdir succeeded or exist_ok is true and we got EEXIST
    ret = 0;  
    goto CLEANUP;  // success
  }

  // else dup the string and try recursive mkdir
  iter_path = strdup(path);
  iter_len  = strlen(iter_path);

  long i =  1;  // next place to look for '/' (skip any initial '/')
  long j = -1;  // location of last place we changed a '/' to '\0'

  for (; i <= iter_len; i++) {
    if (j >= 0) {
      // put back the '/'
      iter_path[j] = '/';
      j = -1;
    }
    if (iter_path[i-1] != '/' && (iter_path[i] == '/' || iter_path[i] == '\0')) {
      j = i;
      iter_path[j] = '\0';
      // do the actual mkdir
      errno = 0;
      ret   = mkdir(iter_path, perms);
      if (0 == ret && gid >= 0) {
        if (chown(path, -1 /* don't change owner */, gid /* only change gid */))
          mprint(MY_PROC, 0, "WARNING: chown failed (%d:%s)\n",
                 errno, strerror(errno));
      }
      if (ret < 0 && errno != EEXIST)
        goto CLEANUP;  // failure
      //printf("mkdir for %s  %s\n", iter_path, (ret) ? strerror(errno) : "");
    }
  }

CLEANUP:
  free(iter_path);

  return ret;
}
