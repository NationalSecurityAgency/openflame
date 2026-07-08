#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <libgen.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

// Note: can only be used in _private_ headers
#include "config.h"

#ifndef _XOPEN_SOURCE
#define _XOPEN_SOURCE 500
#endif
#include <ftw.h>

#include <bitops.h>
#include <fletcher64.h>
#include <mpp_utilV4.h>

#ifndef MAX
#define MAX(A,B)  (((A)>(B))?(A):(B))
#endif
#ifndef MIN
#define MIN(A,B)  (((A)<(B))?(A):(B))
#endif

static int64_t
get_amount (const char *str)
{
  long double val;
  int         pos;
  int64_t     ret;

  if (NULL == str) {
    printf("NULL string!\n");
    return -1;
  }

  if (1 == sscanf(str, "%Lf%n", &val, &pos)) {
    char s = str[pos];

    if (isalpha(s) && strchr("ptgmkb", tolower(s))) {
      const int64_t mul = (isupper(s)) ? 1000 : 1024;

      switch (tolower(s)) {
        case 'p':  val *= mul;  // fallthrough
        case 't':  val *= mul;  // fallthrough
        case 'g':  val *= mul;  // fallthrough
        case 'm':  val *= mul;  // fallthrough
        case 'k':  val *= mul;  // fallthrough
        case 'b':  val *= 1;
          break;
      }
    }
    ret = (int64_t) val;
    // make sure we didn't change sign!  (can happen if input is ~2^63 - epsilon)
    if ((ret * val) < 0) {
      printf("ERROR: changed sign in conversion %Le -> %ld\n", val, ret);
      return -2;
    }
  }
  else {
    printf("no match for <%s>\n", str);
    return -3;
  }

  return ret;
}

#define WAIT_FOR_DONE_SECS  1.3

#define APP_PATH_MAX   4097

/////////////////////////////////////////////////
//
// symmetric work array for distributing work 

typedef struct {
  char    path[APP_PATH_MAX];
  int64_t start;
  int64_t stop;
} work_t;

// each PE will have a symmetric circular queue
// we need to balance keeping PEs busy (larger queue) vs.
// load-balancing (smaller queue)
#define LIST_COUNT   16L  // recommend power-of-2 due to mod !!

static work_t work[LIST_COUNT];
//
/////////////////////////////////////////////////

/////////////////////////////////////////////////
//
// head_counter and tail_counter are symmetric and will control access to the queue
// Note: they are absolute _not_ mod queue size
// main_pe enqueues work to the head by incrementing head_count
// worker dequeues work by incrementing tail_count
//   in other case they must first read the existing value(s) of both variables
//   by doing atomic add of zero (in the proper order to avoid races!)
static long head_counter = 0;
static long tail_counter = 0;
//
static long event_done = 0;
//
/////////////////////////////////////////////////

/////////////////////////////////////////////////
// global so that enqueue_work (called by ftw) can access them
static struct opt {
  int64_t chunk_size;
  int64_t min_size;
  int64_t max_size;
  int64_t max_file_count;
  int64_t max_bytes;
  int     digest;
} opt;
/////////////////////////////////////////////////

/////////////////////////////////////////////////
// global so that each PE can track its work done
static int64_t my_work_count = 0;
static int64_t my_bytes_read = 0;
/////////////////////////////////////////////////

/////////////////////////////////////////////////
// test mode
enum test_mode_e {
  test_normal,  // normal mode = test mode off
  test_open,    // open file only (no read)
  test_none     // don't open or read
};
static enum test_mode_e test_mode = test_normal;
/////////////////////////////////////////////////

/////////////////////////////////////////////////
// wait mode
enum wait_mode_e {
  w_none,   // normal mode = busy wait
  w_nanosleep, // sleep for 10^-4 secs
  w_sleep   // sleep(1)
};
/////////////////////////////////////////////////

enum digest_e {
  digest_null = 0, digest_sha256, digest_fl64,
  digest_count
};

#if HAVE_SHA256
  #include <openssl/sha.h>
  #define DIGEST_DEFAULT digest_sha256
#else
  #define DIGEST_DEFAULT digest_fl64
#endif

static void
do_one_digest (work_t *job, uint8_t *buf, int64_t amount)
{
  // first do mod 2 and mod 2^64 sums
  uint64_t sum = 0;
  uint64_t xor = 0;
  for (int64_t i = 0; i < amount; i+=8) {
    uint64_t x = 0;
    for (int64_t j = 0; j < 8; j++) {
      x <<= 8;
      if ((i+j) < amount)
        x ^= buf[i+j];
    }
    sum += x;
    xor ^= x;
    //mprint(0, 5, "%9ld  x %016lx  sum(%016lu)  xor(%016lx)\n", i, x, sum, xor);
  }

  if (digest_sha256 == opt.digest) {
#if HAVE_SHA256
    uint8_t digest[SHA256_DIGEST_LENGTH] = {0};
    
    SHA256_CTX c;
    SHA256_Init(&c);                 // init CTX
    SHA256_Update(&c, buf, amount);  // digest buf
    SHA256_Final(digest, &c);        // finalize and output digest

    char string[1 + 2*SHA256_DIGEST_LENGTH] = {0};  // nibbles + \0
    int  string_len = sizeof(string);
    for (int i = 0; i < SHA256_DIGEST_LENGTH; ++i) {
      snprintf(&string[2*i], string_len - 2*i, "%02x", digest[i]);
    }
    // issue as one mprint to get atomicity of lines:
    mprint_np(MY_PROC, 0, "%s(%s)  %15ld  %10ld  sum(%016lx)  xor(%016lx)  %s\n",
              "sha256", string, job->start, amount, sum, xor, job->path);
#else
    mprint(MY_PROC, 0, "ERROR: sha-256 not available!!\n");
    mpp_exit(1);
#endif
  }
  else if (digest_fl64 == opt.digest) {
    uf_check_t fl64 = {0};
    fl64 = fletcher64mem(buf, amount, fl64);
    mprint_np(MY_PROC, 0, "%s(%08x%08x)  %15ld  %10ld  sum(%016lx)  xor(%016lx)  %s\n",
              "fl64", fl64.sum0, fl64.sum1,
              job->start, amount, sum, xor, job->path);
  }
  else {  // digest_null:
    mprint_np(MY_PROC, 0, "%s(0)  %15ld  %10ld  sum(%016lx)  xor(%016lx)  %s\n",
              "null", job->start, amount, sum, xor, job->path);
  }

  ++my_work_count;
}

// Note: cache last open file and path, only reopen if neeeded

static void
do_one_job (work_t *job)
{
  // data we will save from call to call:
  static uint8_t *buf = NULL;
  static int      fd  = -1;
  static char     last_path[APP_PATH_MAX] = "";

  int64_t ret    = 0;
  int64_t amount = 0;

  mprint(MY_PROC, 3, "            @ %12ld %s\n", job->start, job->path);

  if (test_none == test_mode) {
    mprint(MY_PROC, 1, "skipping open and read:  %12ld %s\n", job->start, job->path);
    goto AFTER_WORK;
  }

  if (fd >= 0 && 0 == strcmp(last_path, job->path)) {
    mprint(MY_PROC, 3, "re-using open fd for %s\n", job->path);
    goto AFTER_OPEN;
  }
  
  if (fd >= 0) {
    ret = close(fd);
    fd = -1;
    if (ret < 0)
      mprint(MY_PROC, 0, "WARNING: close failed - %s\n", strerror(errno));
  }

  fd = open(job->path, O_RDONLY);
  if (fd < 0) {
    mprint(MY_PROC, 0, "ERROR: open(%s) failed - %s\n", job->path, strerror(errno));
    mpp_exit(1);
  }
  // save path to allow for caching of open fd...
  strncpy(last_path, job->path, sizeof(last_path));

 AFTER_OPEN:
  if (test_open == test_mode) {
    mprint(MY_PROC, 1, "skipping read:  %12ld %s\n", job->start, job->path);
    goto AFTER_WORK;
  }

  if (NULL == buf) {
    // we assume chunk size is constant...
    buf = malloc(opt.chunk_size);
    if (NULL == buf) {
      mprint(MY_PROC, 0, "ERROR: malloc failed\n");
      mpp_exit(1);
    }
    mprint(MY_PROC, (0==MY_PROC) ? 1 : 2, "malloc-ed %ld bytes\n", opt.chunk_size);
  }

  ret = lseek(fd, job->start, SEEK_SET);
  if (ret < 0) {
    mprint(MY_PROC, 0, "ERROR: lseek of %s to %ld failed - %s\n",
            job->path, job->start, strerror(errno));
    mpp_exit(1);
  }

  amount = job->stop - job->start;
  if (amount > opt.chunk_size) {
    mprint(MY_PROC, 0, "ERROR: amount (%ld) > chunk_size (%ld)\n", amount, opt.chunk_size);
    mpp_exit(1);
  }
  if (amount < 0) {
    mprint(MY_PROC, 0, "ERROR: amount (%ld) < 0\n", amount);
    mpp_exit(1);
  }
  ret = read(fd, buf, amount);
  if (ret != amount) {
    if (ret < 0)
      mprint(MY_PROC, 0, "ERROR: bad read of %s @ %ld - %s\n", 
              job->path, job->start, strerror(errno));
    else
      mprint(MY_PROC, 0, "ERROR: bad read of %s @ %ld - ret %ld\n", 
              job->path, job->start, ret);
    mpp_exit(1);
  }
  my_bytes_read += ret;

  do_one_digest(job, buf, amount);

 AFTER_WORK:
  ;
}

// worker() modifies tail_counter and NOT head_counter

static int
worker (enum wait_mode_e wait_mode)
{
  int64_t curr_head   = 0;
  int64_t curr_tail   = 0;

  // wall time at which we started waiting for work
  double wait_for_work_time = wall();

  while (1) {

    curr_head = mpp_long_fadd(&head_counter, 0, MY_PROC);  // read head first to avoid race
    curr_tail = mpp_long_fadd(&tail_counter, 0, MY_PROC);

    if (curr_head < curr_tail) {
      // bug
      mprint(MY_PROC, 0, "ERROR: curr_head %ld < curr_tail %ld\n", curr_head, curr_tail);
      mpp_exit(1);
    }

    // be sure we've checked our queue before looking for "global done"
    if (curr_head == curr_tail) {
      double now = wall();
      
      if ((now - wait_for_work_time) > WAIT_FOR_DONE_SECS) {
        if (mpp_test_event(&event_done)) {
          mprint(MY_PROC, 2, "event_done is TRUE\n");
          return 0;
        }
      }
      
      // nothing to do so retry...
      // ... after using our chosen wait strategy
      switch (wait_mode) {
      case w_none:
        break;
      case w_nanosleep:
        mpp_nanosleep(1.0e5);  // 10^5 ns = 10^-4 sec
        break;
      case w_sleep:
        sleep(1);
        break;
      default:
        mprint(MY_PROC, 0, "ERROR: unknown wait mode %d\n", wait_mode);
        mpp_exit(1);
        break;
      }
      // retry:
      continue;
    }

    // grab work then increment tail
    work_t new = work[curr_tail % LIST_COUNT];
    memset(&work[curr_tail % LIST_COUNT], 0, sizeof(work_t));  // zero
    mpp_long_fadd(&tail_counter, 1, MY_PROC);

    do_one_job(&new);
    wait_for_work_time = wall();  // reset wall time at which we started waiting for work
  }

  mprint(MY_PROC, 0, "ERROR: should be unreachable!!!\n");
  mpp_exit(1);
}

// try_enqueue modifies head_counter and NOT tail_counter

static int
try_enqueue (int pe, const char *fpath, int64_t offset, int64_t st_size)
{
  int64_t curr_head = 0;
  int64_t curr_tail = 0;

  // must access carefully to avoid races
  curr_tail = mpp_long_fadd(&tail_counter, 0, pe);  // read tail first to avoid race
  curr_head = mpp_long_fadd(&head_counter, 0, pe);

  if (curr_head < curr_tail) {
    // bug
    mprint(MY_PROC, 0, "ERROR: curr_head %ld < curr_tail %ld\n", curr_head, curr_tail);
    mpp_exit(1);
  }
  if ((curr_head - curr_tail) >= LIST_COUNT) {
    if ((curr_head - curr_tail) > LIST_COUNT)
      mprint(MY_PROC, 0, "WARNING: curr_head %ld - curr_tail %ld > LIST_COUNT %ld\n",
              curr_head, curr_tail, LIST_COUNT);
    // unable to enqueue
    return -1;
  }

  // enqueue to head and increment...
  mprint(MY_PROC, 3, "to PE %4d @ %12ld %s\n", pe, offset, fpath);

  work_t new;
  strncpy(&new.path[0], fpath, sizeof(new.path)-1);
  new.start = offset;
  new.stop  = MIN(offset + opt.chunk_size, st_size);
  mpp_put(&work[curr_head % LIST_COUNT], &new, 1, pe);
  // now do atomic add to really enqueue
  mpp_long_fadd(&head_counter, 1, pe);

  return 0;
}

// Note: if queues are full we handle the job ourself
//       this should also allow for single CPU case to work

static int
enqueue_work (const char *fpath, const struct stat *sbuf, int typeflag)
{
  static int next_pe = 0;
  int        max_tries;
  int64_t    i;

  if (FTW_F != typeflag)
    // skip all but regular files
    return 0;

  // check limits
  if (opt.min_size >= 0 && sbuf->st_size < opt.min_size)
    return 0;

  if (opt.max_size >= 0 && sbuf->st_size > opt.max_size)
    return 0;

  if (0 == opt.max_file_count)
    return 1;  // terminate file tree walk

  if (opt.max_file_count > 0)
    // decrement for next time
    --opt.max_file_count;

  if (0 == opt.max_bytes)
    return 1;  // terminate file tree walk

  if (opt.max_bytes > 0)
    // decrement for next time, but don't allow it to go negative
    // as negative means the limit is unset
    opt.max_bytes = MAX(opt.max_bytes - sbuf->st_size, 0);

  // break up file into chunk
  i = 0;
  while (i < sbuf->st_size) {
    // limit how hard we'll try to enqueue to another (fallback is to do ourself)
    max_tries = MIN(20, PROCS);

    // try to assign work to some other PE
    while (max_tries > 0) {
      // handle some bad cases
      if (next_pe == MY_PROC)
        next_pe++;
      if (next_pe >= PROCS)
        next_pe = 0;
      
      if (next_pe >= 0 && next_pe < PROCS && next_pe != MY_PROC) {
        if (0 == try_enqueue(next_pe, fpath, i, sbuf->st_size)) {
          // success
          next_pe++;
          goto NEXT_CHUNK;
        }
      }
        
      max_tries--;
      next_pe++;
    }

    // just do it ourself...
    {
      work_t new;

      strncpy(&new.path[0], fpath, sizeof(new.path)-1);
      new.start = i;
      new.stop  = MIN(i + opt.chunk_size, sbuf->st_size);
      do_one_job(&new);
    }

  NEXT_CHUNK:
    i += opt.chunk_size;
  }


  return 0;
}

static int
do_mppcksum (char *path,  int64_t max_fds, enum wait_mode_e wait_mode)
{
  int ret = 0;
  const int main_pe = PROCS/2;

  mprint_np(0, 0,
            "\n"
            "parameters for this run:\n"
            "\ttop dir     %s\n"
            "\tchunk size  %ld\n"
            "\tdigest      %d\n"
            "\tmin size    %ld\n"
            "\tmax size    %ld\n"
            "\tmax files   %ld\n"
            "\tmax bytes   %ld\n"
            "\tmax fds     %ld\n"
            "\twait mode   %d\n"
            "\ttest mode   %d\n"
            "\t\n"
            , path, opt.chunk_size, opt.digest, opt.min_size, opt.max_size,
            opt.max_file_count, opt.max_bytes, max_fds,  wait_mode,  test_mode);

  if (opt.digest < 0 || opt.digest >= digest_count) {
    mprint_np(0, 0, "invalid digest %d\n", opt.digest);
    return -1;
  }
#if 0 == HAVE_SHA256
  if (digest_sha256 == opt.digest) {
    mprint_np(0, 0, "invalid digest %d  SHA-256 not available\n", opt.digest);
    return -1;
  }
#endif  

  if (main_pe == MY_PROC) {
    mprint(MY_PROC, 1, "this PE is main_pe that calls ftw()...\n");
    ret = ftw(path, &enqueue_work, max_fds);
    if (ret < 0)
      mprint(MY_PROC, 0, "WARNING: ftw returned %d\n", ret);
    // notify we are done
    mpp_quiet();
    mpp_set_event(&event_done);
  }
  else {
    ret = worker(wait_mode);
    if (ret < 0)
      mprint(MY_PROC, 0, "WARNING: do_work(%s) returned %d\n", path, ret);
  }

  return 0;
}

int
main (int argc, char *argv[])
{
  char   *path       = NULL;
  int64_t max_fds    = 499;
  double  start_time = wall();

  // part of global 'opt' used due to ftw() interface
  opt = (struct opt) {
    .chunk_size     = get_amount("64m"),
    .min_size       = -1,
    .max_size       = -1,
    .max_file_count = -1,
    .max_bytes      = -1,
    .digest         = DIGEST_DEFAULT
  };
    
  enum wait_mode_e wait_mode = w_none;

  argc = mpp_util_init(argc, argv, NULL);

  if (argc < 3) {
    goto USAGE;
  }

  {
    int o;
    
    while ((o = getopt(argc, argv, "d:c:g:s:S:m:b:o:w:t:h")) >= 0) {
      switch (o) {
        case 'd': path = optarg;                          break;
        case 'c': opt.chunk_size = get_amount(optarg);    break;
        case 'g': opt.digest = atoi(optarg);              break;
        case 's': opt.min_size = get_amount(optarg);      break;
        case 'S': opt.max_size = get_amount(optarg);      break;
        case 'm': opt.max_file_count = atol(optarg);      break;
        case 'b': opt.max_bytes = get_amount(optarg);     break;
        case 'o': max_fds = atol(optarg);                 break;
        case 'w': wait_mode = atoi(optarg);               break;
        case 't': test_mode = atol(optarg);               break;
        
        case 'h':
        default:
        USAGE:
          mprint_np(0, 0, "Usage:\t%s <args>\n", basename(argv[0]));
          mprint_np(0, 0, "\t-d directory tree, or path to a single file\n");
          mprint_np(0, 0, "\t-c file chunk size[S]\n");
          mprint_np(0, 0, "\t-g <digest_no> %d=null, %d=sha-256, %d=fletcher64\n",
                    digest_null, digest_sha256, digest_fl64);
          mprint_np(0, 0, "\t-s min file size[S]\n");
          mprint_np(0, 0, "\t-S max file size[S]\n");
          mprint_np(0, 0, "\t-m max files to check\n");
          mprint_np(0, 0, "\t-b max bytes to process\n");
          mprint_np(0, 0, "\t-o max open dirs for ftw (EXPERT)\n");
          mprint_np(0, 0, "\t-w wait mode - %d=busywait, %d=nanosleep(10^5ns), %d=sleep(1sec)\n",
                    w_none, w_nanosleep, w_sleep);
          mprint_np(0, 0, "\t-t test_mode - %d=normal, %d=open only, %d=do nothing (EXPERT)\n",
                    test_normal, test_open, test_none);
          mprint_np(0, 0, "\t\n");
        
          mprint_np(0, 0, "\t[S] means we accept suffixes - k, m, g, t, p for 1024^x\n");
          mprint_np(0, 0, "\t                               K, M, G, T, P for 1000^x\n");
          mprint_np(0, 0, "\t\n");
#if HAVE_SHA256
          mprint_np(0, 0, "\tavailable digests:\tnull, SHA-256 and fletcher64\n");
#else
          mprint_np(0, 0, "\tavailable digests:\tnull and fletcher64\n");
#endif          
          mprint_np(0, 0, "\t\n");
        
          // print MPP options and exit<-true
          mpp_usage(true);
          break;
      }
    }
  }

  if (NULL == path) {
    mprint(0, 0, "must specify a file or directory!!!\n");
    goto USAGE;
  }

  mpp_clear_event(&event_done);
  mpp_barrier(1);
  do_mppcksum(path, max_fds, wait_mode);

  {
    int64_t tot_work_count = mpp_accum_long(my_work_count);
    int64_t tot_bytes_read = mpp_accum_long(my_bytes_read);
    double  elapsed_time   = wall() - start_time;

    elapsed_time = MAX(elapsed_time, 1.0e-9);
    mprint(MY_PROC, (0==MY_PROC) ? 1 : 2, "did %6ld of %9ld chunks - 1 in %.1f\n",
            my_work_count, tot_work_count,
            (my_work_count > 0.) ? (tot_work_count / my_work_count) : 0.);
    mprint_np(0, 0, "\n");
    mprint_np(0, 0, "\ttotal chunks of work:     %ld\n", tot_work_count);
    mprint_np(0, 0, "\ttotal bytes read:         %ld\n", tot_bytes_read);
    mprint_np(0, 0, "\toverall processing rate:  %.3f GiB/sec\n",
               tot_bytes_read / (1uL<<30) / elapsed_time);
    mprint_np(0, 0, "\n");
  }

  {
    int my_pe = MY_PROC;
    mpp_util_fin();  // tear down mpp_utilV4

    // I wanted this output to be the very last thing (after mpp fin stuff)
    if (0 == my_pe) {
      const char *msg1 =
        "to get a simple, well-defined hash of all hashes run:\n"
        "  grep sha256\\( <output_file> | cut -b 1-72 | grep -v grep | sort | sha256sum\n\n";
      
      const char *msg2 =
        "to make a well-ordered file suitable for diff:\n"
        "  grep sha256\\( <output_file> | sort -k 1,1\n\n";
      
      const char *msg3 = " Adjust as needed if not using SHA-256.\n";
      
      fprintf(stdout, "\n%s%s%s", msg1, msg2, msg3);
      fprintf(stderr, "\n%s%s%s", msg1, msg2, msg3);
    }
  }

  return 0;
}
