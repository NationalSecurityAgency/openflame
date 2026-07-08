#if _XOPEN_SOURCE < 500
#undef  _XOPEN_SOURCE
#define _XOPEN_SOURCE 500  // needed for pread()
#endif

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

#include <bitops.h>
#include <mpp_utilV4.h>
#include "mpp_utilV4_private.h"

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

static int
parallel_open (const char *path, int flags, mode_t mode)
{
  int64_t n_err = 0;
  int fd = -1;

  fd = open(path, flags, mode);
  n_err = (fd < 0) ? 1 : 0;
  n_err = mpp_accum_long(n_err);

  // try to control verbosity a bit
  if (n_err) {
    mprint(0, 0, "open for %s failed  n_err %ld\n", path, n_err);
    if (n_err == PROCS)
      mprint(0, 0,       "error was %s\n", strerror(errno));
    else if (fd < 0)
      mprint(MY_PROC, 0, "error was %s\n", strerror(errno));

    mpp_exit(1);
  }

  return fd;
}

static void
make_random (uint8_t *buf, long io_size, brand_t *br)
{
  int64_t i, todo;
  uint64_t x;

  while (io_size > 0) {
    x = brand(br);
    todo = MIN(8, io_size);

    for (i = 0; i < todo; i++) {
      *buf++ = x & 0xff;
      x >>= 8;
    }
    io_size -= todo;
  }
}

static int
do_copy (const char *src_path, const char *dst_path, int64_t initial_offset,
         int64_t chunk_size, bool dont_copy, bool trial_run, int64_t write_only_size)
{
  int      src       = -1;
  int      dst       = -1;
  int      ret       = 0;
  int64_t  n_err     = 0;
  uint8_t *buf       = NULL;
  int64_t  file_size = 0;

  // only used for write_only case
  brand_t br;
  brand_init(&br, MY_PROC);

  mprint(0, 0, "mpp copy from %s to %s starting at offset %ld with chunk_size of %ld bytes\n",
          src_path, dst_path, initial_offset, chunk_size);

  buf = malloc(chunk_size);
  n_err = (NULL == buf) ? 1 : 0;
  n_err = mpp_accum_long(n_err);
  if (n_err) {
    mprint(0, 0, "malloc failed (%ld)\n", n_err);
    mpp_exit(1);
  }

  if (write_only_size > 0) {
    file_size = write_only_size;
  }
  else {
    struct stat sbuf;
    
    ret = mpp_stat(src_path, &sbuf);
    if (ret < 0) {
      mprint(0, 0, "mpp_stat failed: %d\n", ret);
      mpp_exit(1);
    }
    if (!S_ISREG(sbuf.st_mode)) {
      mprint(0, 0, "ERROR: not a regular file\n");
      mpp_exit(1);
    }
    mprint(0, 0, "source file has size %ld bytes\n", sbuf.st_size);
    file_size = sbuf.st_size;

    ret = mpp_stat(dst_path, &sbuf);
    if (ret >= 0) {
      mprint(0, 0, "dest file exists and has size %ld bytes\n", sbuf.st_size);
      if (sbuf.st_size > file_size)
        mprint(0, 0, "!!! WARNING: dest size exceeds source size !!!\n");
    }
  }

  if (trial_run) {
    mprint(0, 0, "done with trial run\n");
    goto DONE;
  }

  if (write_only_size <= 0) {
    src = parallel_open(src_path, O_RDONLY, 0);  
  }
  if (!dont_copy) {
    dst = parallel_open(dst_path, O_WRONLY | O_CREAT, 0666);  // allow create, don't truncate first...
  }

  {
    static long Global_offset=0;  // static for Shmem symmetry

    long    offset        = 0;
    long    next_mprint   = 0;
    long    io_size       = 0;
    int     main_pe       = PROCS/2;
    int64_t my_work_count = 0;
    double  start_time    = wall();

    // one guy must init offset
    if (0 == MY_PROC) {
      mpp_long_swap(&Global_offset, initial_offset, main_pe);
    }
    mpp_barrier(1);

    next_mprint = 0;
    while (1) {
      double t;

      t = wall();
      offset = mpp_long_fadd(&Global_offset, chunk_size, main_pe);
      t = wall() - t;
      if (t > 1.0) {
        mprint(MY_PROC, 0, "WARNING: atomic took %.2f secs\n", t);
      }

      if (offset >= file_size) {
        break; // done
      }

      while (offset > next_mprint) {
        // update next reporting location... shoot for 1GiB
        long interval = 1uL << 30;
        
        next_mprint += chunk_size * ceil(interval / (double)chunk_size);
      }
      mprint(MY_PROC, 3, "next_mprint is %15ld\n", next_mprint);
      
      io_size = MIN(chunk_size, file_size-offset);

      {
        // defaults:
        int who   = 0;
        int level = 1;

        if (mprint_get_level() >= 2 || next_mprint == offset) {
          who   = MY_PROC;
          level = 0;
        }
        t = wall() - start_time;
        t = MAX(t, 1.0e-9);
        mprint(who, level, "%9ld bytes @ offset %15ld [%6ld]  <= %8.4f GiB/s\n",
                io_size, offset, my_work_count,
                (offset - initial_offset) / (double)(1L<<30) / t);
      }

      if (src >= 0) {
        mpp_pread_robust(src, buf, io_size, offset, 10, 15., IO_FAIL_EXIT);
      }
      else {
        make_random(buf, io_size, &br);
      }

      // now do the writes
      if (dst >= 0) {
        mpp_pwrite_robust(dst, buf, io_size, offset, 10, 15, IO_FAIL_EXIT);
      }

      my_work_count++;
    }
  }

 DONE:
  if (src >= 0) {
    ret = close(src);
    if (ret < 0)
      mprint(MY_PROC, 0, "WARNING: close of src failed-- %s\n", strerror(errno));
    src = -1;
  }
   
  if (dst >= 0) {
    ret = close(dst);
    if (ret < 0)
      mprint(MY_PROC, 0, "WARNING: close of dst failed-- %s\n", strerror(errno));
    dst = -1;
  }

  if (NULL != buf) {
    free(buf);
    buf = NULL;
  }

  return 0;
}

// use many PEs to copy A->B

int
main (int argc, char *argv[])
{
  int64_t chunk_size      = get_amount("128m");
  int64_t offset          = 0;
  int64_t write_only_size = -1;

  int   opt;
  const char *src_path = NULL;
  const char *dst_path = NULL;
  bool  dont_copy = false;
  bool  trial_run = false;

  argc = mpp_util_init(argc, argv, NULL);

  if (argc < 3) {
    goto USAGE;
  }

  while ((opt = getopt(argc, argv, "s:d:c:o:W:Rth")) >= 0) {
    switch (opt) {
    case 's':
      src_path = optarg;
      break;

    case 'd':
      dst_path = optarg;
      break;

    case 'c':
      chunk_size = get_amount(optarg);
      break;

    case 'o':
      offset = get_amount(optarg);
      break;

    case 'W':
      write_only_size = get_amount(optarg);
      break;

    case 'R':
      dont_copy = true;
      break;

    case 't':
      trial_run = true;
      break;

    case 'h':
    default:
    USAGE:
      mprint_np(0, 0, "Usage:\t%s <args>\n", basename(argv[0]));
      mprint_np(0, 0, "\t-s source file path\n");
      mprint_np(0, 0, "\t-d destination file path\n");
      mprint_np(0, 0, "\t-c chunk size[S]\n");
      mprint_np(0, 0, "\t-o starting offset in source/dest files[S]\n");
      mprint_np(0, 0, "\t-t if set, just do a trial run and exit\n");
      mprint_np(0, 0, "\t-W output file size[S] - write only of random data (no source)\n");
      mprint_np(0, 0, "\t-R - read only, no copy to destination\n");
      mprint_np(0, 0, "\t-h - for help\n");
      mprint_np(0, 0, "\t\n");
      
      mprint_np(0, 0, "\t[S] means we accept suffixes - k, m, g, t, p for 1024^x\n");
      mprint_np(0, 0, "\t                               K, M, G, T, P for 1000^x\n");
      mprint_np(0, 0, "\t\n");
        
      // print MPP options and exit<-true
      mpp_usage(true);
      break;
    }
  }

  if (dont_copy) {
    dst_path  = "<none>";
  }
  if (write_only_size > 0) {
    src_path = "<none>";
  }

  if (NULL == src_path && write_only_size <= 0) {
    mprint(0, 0, "must specify src!!!\n");
    goto USAGE;
  }
  if (NULL == dst_path && dont_copy == false) {
    mprint(0, 0, "must specify dst!!!\n");
    goto USAGE;
  }

  do_copy(src_path, dst_path, offset, chunk_size, dont_copy, trial_run, write_only_size);

  mpp_util_end();  // this exits
}
