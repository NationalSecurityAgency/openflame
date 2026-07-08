#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <libgen.h>
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <time.h>

#include <bitops.h>
#include <mpp_utilV4.h>
#include <xorspp.h>

#ifndef MAX
#define MAX(A,B)  (((A)>(B))?(A):(B))
#endif
#ifndef MIN
#define MIN(A,B)  (((A)<(B))?(A):(B))
#endif

#define EXPECT_VAL UINT64_C(0x0123456789abcdef)

static int64_t get_amount (const char *str)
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
      int64_t mul;

      if (isupper(s))  mul = 1000;
      else             mul = 1024;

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

static
int make_file (char *path, long nwords)
{
#define ITER (1L<<19)
  static uint64_t work[ITER];

  int fd = open(path, O_RDONLY, 0);
  if (fd >= 0) {
    mprint(MY_PROC, 0, "file %s already exists!  Using it as-is\n", path);
    close(fd);
    return 0;
  }

  // open for writing
  fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd < 0) {
    mprint(SELF, 0, "ERROR: open failed: %s\n", strerror(errno));
    mpp_exit(1);
  }

  uint64_t s0 = mpp_get_seed();
  uint64_t s1 = mpp_get_seed();
  xors_t   rd = xors_init(s0, s1);
  mprint(0, 0, "seeds %016lx %016lx  nwords is %ld\n", s0, s1, nwords);

  uint64_t sum = 0;
  int64_t  pos = 0;
  while (nwords > 0) {
    int64_t niter = MIN(ITER, nwords);

    mprint(MY_PROC, 1, "writing %ld words  (%ld remaining)\n", niter, nwords);

    for (int64_t i = 0; i < niter; ++i) {
      work[i] = xorspp(&rd);
      sum    ^= work[i];
    }
    if (niter == nwords) {
      // force interesting sum
      work[niter-1] ^= sum ^ EXPECT_VAL;
    }

    mpp_pwrite_robust(fd,
                      (uint8_t *)&work[0],
                      niter * sizeof(uint64_t),
                      pos   * sizeof(uint64_t),
                      30, 2, IO_FAIL_EXIT);
    pos    += niter;
    nwords -= niter;
  }
  close(fd);

  return 0;
}

int main (int argc, char *argv[])
{
  char   *path          =  NULL;
  long    nwords        =  1L << 23;
  int     num_readers   =  0;
  int64_t mmap_offset   = -1;
  ulong   file_opt      =  0;

  argc = mpp_util_init(argc, argv, mpp_init_null(0));

  {
    int opt;

    while ((opt = getopt(argc, argv, "f:n:r:m:Sh")) >= 0) {
      switch (opt) {
        case 'f': path = optarg;                          break;
        case 'n': nwords = get_amount(optarg);            break;
        case 'r': num_readers = atoi(optarg);             break;
        case 'm': mmap_offset = strtol(optarg, NULL, 0);  break;
        case 'S': file_opt |= IO_SYMMETRIC_BUFFER;        break;
          
        case 'h':
        default:
        USAGE:
          mprint_np(0, 0,
                    "\nUsage:\t%s <args>\n"
                    "\t-f <path>  filename of file created\n"
                    "\t-n <int>   64-bit words in file (optional) [S]\n"
                    "\t-r <int>   request a particular number of readers (optional)\n"
                    "\t-m <int>   if >= 0, use mpp_mmap at this offset rather than mpp_cache\n"
                    "\t             hex or octal also supported\n"
                    "\t-S         if set, use a symmetric buffer for mpp_pread\n"
                    "\t\n"
                    "\t[S] means we accept suffixes - k, m, g, t, p for 1024^x\n"
                    "\t                               K, M, G, T, P for 1000^x\n"
                    "\t\n"
                    , basename(argv[0]));
          // print MPP options and exit<-true
          mpp_usage(true);
      }
    }
  }
  if (NULL == path) {
    mprint_np(0, 0, "ERROR: must specify file\n");
    goto USAGE;
  }
  mprint(0, 0, "file is %s  nwords %ld  num_readers %d  file_opt %lx\n",
         path, nwords, num_readers, file_opt);
  if (nwords <= 0) {
    mprint_np(0, 0, "ERROR: nwords must be positive\n");
    goto USAGE;
  }

  if (0 == MY_PROC)
    make_file(path, nwords);
  mpp_barrier(1);

  // try stat
  struct stat st;
  if (mpp_stat(path, &st)) {
    mprint(0, 0, "ERROR: mpp_stat failed!!\n");
    mpp_exit(1);
  }
  mprint(PROCS-1, 0, "size:   %ld bytes  %ld blocks\n", st.st_size, st.st_blksize);
  
  MPP_FILE *mpp_fp = mpp_open_expert(path, O_RDONLY, num_readers, file_opt);
  if (NULL == mpp_fp) {
    mprint(MY_PROC, 0, "ERROR in mpp_open (%s)\n", strerror(errno));
    sleep(1);
    mpp_exit(1);
  }
  mprint_np(0, 0, "using %d active readers\n", mpp_file_get_num_pes(mpp_fp));

  const int64_t work_size=1L<<27;  // words
  uint64_t *work = (file_opt & IO_SYMMETRIC_BUFFER) ? 
    mpp_alloc(work_size * sizeof(uint64_t)) : malloc(work_size * sizeof(uint64_t));
  mpp_assert(work != NULL);

  nwords = mpp_file_size(mpp_fp) / sizeof(uint64_t);
  mprint(0, 0, "nwords is %ld\n", nwords);

  mprint(0, 0, "\n--- mpp_pread_all test ---\n\n");
  uint64_t sum = 0;
  int64_t  pos = 0;
  memset(work, 0, work_size * sizeof(*work));
  while (pos < nwords) {
    int64_t niter = MIN(nwords-pos, work_size);
    // convert to bytes first!
    mpp_pread_all(mpp_fp, work, niter*sizeof(uint64_t), pos*sizeof(uint64_t));

    for (int64_t i = 0; i < niter; ++i)
      sum ^= work[i];

    pos += niter;
  }
  mpp_close(mpp_fp);
  mpp_fp = NULL;
  
  mprint_all(0, "sum is %016lx\n", sum);
  if (sum != EXPECT_VAL)
    mprint(MY_PROC, 0, "WARNING: expected %016lx - diff is %016lx\n", sum, sum^EXPECT_VAL);

  if (mmap_offset < 0) {
    mprint(0, 0, "\n--- mpp_cache test ---\n\n");

    FILE *cache_fp = mpp_cache(path, 0);
    if (NULL == cache_fp) {
      mprint(MY_PROC, 0, "ERROR: caching failed for %s\n", path);
      mpp_exit(1);
    }
    
    sum = 0;
    pos = 0;
    memset(work, 0, work_size * sizeof(*work));
    while (pos < nwords) {
      int64_t niter = MIN(nwords-pos, work_size);
      // convert to bytes first!
      mpp_pread_robust(fileno(cache_fp),
                       (uint8_t*)&work[0],
                       niter * sizeof(uint64_t),
                       pos   * sizeof(uint64_t),
                       30, 2, IO_FAIL_EXIT);
      
      for (int64_t i = 0; i < niter; ++i)
        sum ^= work[i];
      
      pos += niter;
    }
    fclose(cache_fp);
    
    mprint_all(0, "sum is %016lx\n", sum);
    if (sum != EXPECT_VAL)
      mprint(MY_PROC, 0, "WARNING: expected %016lx - diff is %016lx\n", sum, sum^EXPECT_VAL);
  }

  (file_opt & IO_SYMMETRIC_BUFFER) ? mpp_free(work) : free(work);
  work = NULL;

  if (mmap_offset >= 0) {
    mprint(0, 0, "\n--- mpp_mmap test @ offset %ld ---\n\n", mmap_offset);

    size_t byte_count = 0;
    work = mpp_mmap(&byte_count, path, 0, mmap_offset);
    if (NULL == work) {
      mprint(MY_PROC, 0, "ERROR: mpp_mmap failed\n");
      sleep(1);
      mpp_exit(1);
    }

    sum = 0;
    nwords = byte_count / sizeof(*work);
    for (int64_t i = 0; i < nwords; ++i)
      sum ^= work[i];
    mprint_all(0, "sum is %016lx  (byte_count %zd  nwords %ld)\n", sum, byte_count, nwords);
    if (0 == mmap_offset && sum != EXPECT_VAL)
      mprint(MY_PROC, 0, "WARNING: expected %016lx - diff is %016lx\n", sum, sum^EXPECT_VAL);
    
    if (mpp_munmap(work, byte_count))
      mprint(MY_PROC, 0, "ERROR: mpp_unmap failed\n");
    work = NULL;
    byte_count = 0;
  }

  mpp_util_end();  // this exits
}
