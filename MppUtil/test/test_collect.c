#include <bitops.h>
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

static void
make_perm (int32_t n, int32_t *perm, xors_t *rd)
{
  // exchange algorithm
  perm[0] = 0;
  for (int32_t i = 1; i < n; i++) {
    int32_t j = xorspp(rd) % (i+1);
    if (j < i) {
      int32_t k = perm[j];
      perm[j] = i;
      perm[i] = k;
    }
    else {
      perm[i] = i;
    }
  }
}

static int
make_random_involution(int32_t *perm, int64_t len, xors_t *rd)
{
  int ret = 0;

  int32_t *pi     = calloc(len, sizeof(int32_t));
  int32_t *pi_inv = NULL;
  int32_t *swap   = NULL;

  mpp_assert(NULL != pi);

  // make a random perm:
  make_perm(len, pi, rd);

  if (1) {
    // write down the involution
    for (int64_t i = 0; i < len; i+=2) {
      if ((i+1) < len) {
        perm[pi[  i]] = pi[1+i];
        perm[pi[1+i]] = pi[  i];
      }
      else {
        // fixed point:
        perm[pi[i]] = pi[i];
      }
    }
  }
  else {
    // this is overkill for a random involution:
    pi_inv = calloc(len, sizeof(int32_t));
    swap   = calloc(len, sizeof(int32_t));

    mpp_assert(NULL != pi_inv);
    mpp_assert(NULL != swap);

    // write down its inverse
    for (int64_t i = 0; i < len; i++) {
      pi_inv[pi[i]] = i;
    }
    
    // write down structured involution which swaps adjacent guys:
    for (int64_t i = 0; i < len; i+=2) {
      if ((i+1) < len) {
        // swap:
        swap[i  ] = i+1;
        swap[i+1] = i;
      }
      else {
        // identity:
        swap[i] = i;
      }
    }
    
    // our random involution is the structured swap[] guy conjugated by the random pi
    for (int64_t i = 0; i < len; i++) {
      perm[i] = pi[swap[pi_inv[i]]];
    }
  }

  // confirm it's an involution
  for (int64_t i = 0; i < len; i++) {
    //printf(" %3d", perm[i]);
    if (perm[perm[i]] != i) {
      mprint(MY_PROC, 0, "ERROR: involution test failed at position %ld of %ld\n", i, len);
      ret = -1;
      goto DONE;
    }
  }
  
DONE:
  //printf("\n");
  
  free(swap);
  free(pi);
  free(pi_inv);

  return ret;
}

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

enum mode_e {
  mode_cd=1,  mode_equal=2, mode_gather=4, mode_collect=8, mode_balance=16, mode_sendrecv=32, 
  mode_all=-1
};

int
main (int argc, char *argv[])
{
  uint64  seed       = 0;
  int64_t data_count = 4096;
  int64_t iter_count = 0;
  int     mode       = mode_all;

  argc = mpp_util_init(argc, argv, mpp_init_null(0));

  {
    int opt;

    while ((opt = getopt(argc, argv, "n:i:m:h")) >= 0) {
      switch (opt) {
        case 'n':
          data_count = get_amount(optarg);
          break;

        case 'i':
          iter_count = get_amount(optarg);
          break;

        case 'm':
          mode = strtoul(optarg, NULL, 16);
          break;

        case 'h':
        default:
        USAGE:
          mprint_np(0, 0, "Usage:\t%s <args>\n", basename(argv[0]));
          mprint_np(0, 0, "\t-n <int>  words per send/recv (also max words per PE for balance) [S]\n");
          mprint_np(0, 0, "\t-i <int>  iters per test [S]\n");
          mprint_np(0, 0, "\t-m <hex>  mode bits to select tests (default: %x)\n", mode);
          mprint_np(0, 0, "\t\n");
          mprint_np(0, 0, "\tmode bit 0x%02x -> collect/distribute test\n", mode_cd);
          mprint_np(0, 0, "\tmode bit 0x%02x -> is_equal test\n", mode_equal);
          mprint_np(0, 0, "\tmode bit 0x%02x -> allgather test\n", mode_gather);
          mprint_np(0, 0, "\tmode bit 0x%02x -> single-word collect test\n", mode_collect);
          mprint_np(0, 0, "\tmode bit 0x%02x -> balance test\n", mode_balance);
          mprint_np(0, 0, "\tmode bit 0x%02x -> send/recv test\n", mode_sendrecv);
          mprint_np(0, 0, "\t\n");
          mprint_np(0, 0, "\t[S] means we accept suffixes - k, m, g, t, p for 1024^x\n");
          mprint_np(0, 0, "\t                               K, M, G, T, P for 1000^x\n");
          mprint_np(0, 0, "\t\n");

          // print MPP options and exit<-true
          mpp_usage(true);
      }
    }
  }

  if (data_count <= 0) {
    mprint_np(0, 0, "bad data_count %ld\n", data_count);
    goto USAGE;
  }
  if (iter_count <= 0) {
    mprint_np(0, 0, "bad iter_count %ld\n", iter_count);
    goto USAGE;
  }

  seed = mpp_get_seed();        // per-PE seeds
  seed = mpp_accum_long(seed);  // now all have same seed

  mprint_np(0, 0, "words %ld  iters %ld  mode 0x%x  seed %016lx\n",
             data_count, iter_count, mode, seed);

  int64_t i;

  if (mode & mode_cd) {
    int64_t num, nerr = 0;
    
    for (int iter = 0; iter < 16; ++iter) {
      // a smaller but irregular collect test:
      xors_t rd = xors_init(seed, iter);
      const int this_root = xorspp(&rd) % PROCS;

      mprint_all(1, "this_root %d  seed %016lx  iter %5d\n", this_root, seed, iter);
      
      size_t my_bytes  = 0;
      size_t tot_bytes = 0;
      size_t max_bytes = 255*PROCS;

      uint8_t *src = malloc(255);
      uint8_t *dst = (this_root == MY_PROC) ? malloc(max_bytes) : NULL;
      if (NULL == src) {
        mprint(MY_PROC, 0, "ERROR: failed to allocate src\n");
        mpp_exit(1);
      }
      if (this_root == MY_PROC && NULL == dst) {
        mprint(MY_PROC, 0, "ERROR: failed to allocate dst\n");
        mpp_exit(1);
      }
      
      for (int pe = 0; pe < PROCS; ++pe) {
        size_t bytes = xorspp(&rd) & 0xff;  // 0-255 bytes per PE
        tot_bytes += bytes;
        
        if (MY_PROC == pe) {
          my_bytes = bytes;
          for (int i = 0; i < bytes; ++i) {
            src[i] = xorspp(&rd);
          }
        }
        else {
          for (int i = 0; i < bytes; ++i) {
            (void)xorspp(&rd);  // other PEs have to gen and toss these outputs
          }
        }
      }
      num = mpp_buffered_collect(dst, max_bytes, src, my_bytes, this_root);
      if (num < 0 || num != tot_bytes) {
        mprint(MY_PROC, 0, "ERROR: collect returned %ld  (expected %zd)\n", num, tot_bytes);
        mpp_exit(1);
      }
      
      // did it work?
      rd = xors_init(seed, iter);  // re-seed
      (void) xorspp(&rd);  // consume 1 for root

      if (this_root == MY_PROC) {
        int64_t ind = 0;

        nerr = 0;
        for (int pe = 0; pe < PROCS; ++pe) {
          size_t bytes = xorspp(&rd) & 0xff;
          for (int i = 0; i < bytes; ++i) {
            uint8_t expect = xorspp(&rd);
            if (expect != dst[ind]) {
              mprint(MY_PROC, 0, "ERROR(2):  dst[%8ld]  %02x != %02x\n", ind, dst[ind], expect);
              ++nerr;
            }
            ++ind;
          }
        }
        mprint_np(MY_PROC, 0, "collect: %s\n", (nerr > 0) ? "FAILURE" : "SUCCESS");        
      }
      free(src);  src = NULL;
      free(dst);  dst = NULL;
    }

    {
      int myid = MY_PROC;
      int numprocs = PROCS;
      const int root = PROCS-1;
    
      // we will collect 1+i items from pe i
      int *x = NULL;
    
      x = malloc((myid+1) * sizeof(*x));
      if (NULL == x) {
        mprint(MY_PROC, 0, "ERROR: malloc failed for x\n");
        mpp_exit(1);
      }
      for (i = 0; i <= myid; ++i)
        x[i] = ((myid + 1) << 16) ^ (i+1);
    
      int *y = NULL;
      size_t total = 0;
      nerr = 0;
      if (root == myid) {
        total = numprocs * numprocs * sizeof(int);
        y = malloc(total);
        if (NULL == y) {
          mprint(MY_PROC, 0, "ERROR: malloc failed for y\n");
          ++nerr;
        }
      }
      nerr = mpp_accum_long(nerr);
      if (nerr > 0) {
        mprint(0, 0, "WARNING: skipping big test due to too much memory needed!!\n");
        free(x);  x = NULL;
        free(y);  y = NULL;
        nerr = 0;
        goto AFTER_BIG_TEST;
      }

      num = mpp_buffered_collect(y, total, x, (myid+1)*sizeof(int), root);
    
      if (root == myid) {
        const long tot=num/sizeof(int);
      
        mprint(MY_PROC, 0, "\n");
        for (i = 0; i < tot; i++) {
          if (i < 20 || i >= (tot-20))
            mprint(MY_PROC, 0, "%8ld  %04x.%04x\n", i, y[i]>>16, y[i]&0xffff);
        }
        mprint(MY_PROC, 0, "\n");
      
        // did it work?
        i = 0;
        nerr = 0;
        for (int64_t p = 0; p < PROCS; p++)
          for (int64_t n = 0; n <= p; n++) {
            int z = (p+1) << 16;
            z ^= n+1;
            if (z != y[i]) {
              mprint(MY_PROC, 0, "ERROR(1):  %8ld  %08x != %08x  (tot %ld)\n", i, y[i], z, tot);
              nerr++;
            }
            mprint(MY_PROC, 1, "%8ld  %08x  %08x\n", i, y[i], z);
            i++;
          }
        mprint(MY_PROC, 1, "\n");
        mprint_np(MY_PROC, 0, "collect(BIG): %s\n", (nerr > 0) ? "FAILURE" : "SUCCESS");
      }

      // now test distribute
      for (i = 0; i <= myid; i++)
        x[i] = 0x55555555u;
    
      num = mpp_buffered_distribute(x, (1+myid)*sizeof(int), y, total, root);
      if (num != ((1+myid)*sizeof(int)))
        mprint(MY_PROC, 0, "ERROR: mpp_buffered_distribute returned %ld  (expected %ld)\n",
               num, ((1+myid)*sizeof(int)));
    
      // did it work?
      {
        const long tot=num/sizeof(int);
      
        nerr = 0;
        if (tot != myid+1)
          nerr++;
      
        mprint(MY_PROC, 1, "tot is %ld\n", tot);
        for (i = 0; i < myid+1; i++) {
          int z = (myid + 1) << 16;
          z ^= i+1;
        
          if (z != x[i]) {
            mprint(MY_PROC, 0, "ERROR(2):  %8ld  %08x != %08x  (tot %ld)\n", i, x[i], z, tot);
            nerr++;
          }
          else {
            mprint(MY_PROC, 1, "%8ld  %08x  %08x  (tot %ld)\n", i, x[i], z, tot);
          }
        }
        mprint(MY_PROC, 1, "\n");
        nerr = mpp_accum_long(nerr);
        mprint_np(0, 0, "distribute(BIG): %s\n", (nerr > 0) ? "FAILURE" : "SUCCESS");
      }
      free(x);  x = NULL;
      free(y);  y = NULL;
      mpp_nanosleep(1.0e8);
      mprint_np(0, 0, "\n");
    }
  AFTER_BIG_TEST:
    ;  
  }

  if (mode & mode_equal) {
    // is_equal test
    int64_t  k;
    btimer_t bt = btimer_init();
    double   total_time = 0.;
    
    int nerr = 0;
    
    for (k = 0; k < iter_count; k++) {
      btimer_update(&bt);
      nerr += mpp_equal_long(k) ? 0 : 1;
      total_time += btimer_update(&bt);
    }
    
    double min = mpp_min_double(total_time);
    double max = mpp_max_double(total_time);
    mprint_np(0, 0, "equal_long: %s\n", (nerr > 0) ? "FAILURE" : "SUCCESS");
    
    mprint_np(0, 0, "\n");
    mprint_np(0, 0, "%ld is_equals in %.2f seconds  [min time %.2f]\n", iter_count, max, min);
    mprint_np(0, 0, "aggregate is_equal rate was %.2f per second\n", iter_count / max);
    mprint_np(0, 0, "\n");
  }
  
  if (mode & mode_gather) {
    // allgather_long test

    long *arr = mpp_alloc(PROCS * sizeof(*arr));
    if (NULL == arr) {
      mprint(0, 0, "WARNING: mpp_alloc failed, skipping allgather_long test\n");
    }
    else {
      int64_t  k;
      btimer_t bt = btimer_init();
      double   total_time = 0.;

      int nerr = 0;
      
      for (k = 0; k < iter_count; k++) {
        memset(arr, 0xe3, PROCS * sizeof(*arr));

        btimer_update(&bt);
        mpp_allgather_long(arr, PROCS, MY_PROC * (k+1));
        total_time += btimer_update(&bt);

        // check results
        for (i = 0; i < PROCS; i++)
          if (arr[i] != (i*(k+1))) {
            mprint(MY_PROC, 0, "ERROR: iter %ld  arr[%ld] = %ld != %ld\n",
                    k, i, arr[i], i*(k+1));
            nerr++;
          }
      }

      double min = mpp_min_double(total_time);
      double max = mpp_max_double(total_time);
      
      nerr = mpp_accum_long(nerr);
      mprint_np(0, 0, "allgather_long: %s\n", (nerr > 0) ? "FAILURE" : "SUCCESS");

      mprint_np(0, 0, "\n");
      mprint_np(0, 0, "%ld allgathers in %.2f seconds  [min time %.2f]\n", iter_count, max, min);
      mprint_np(0, 0, "aggregate allgather rate was %.2f per second\n", iter_count / max);
      mprint_np(0, 0, "\n");

      if (nerr > 0) {
        mprint(0, 0, "since allgather failed we are just going to exit...\n");
        sleep(1);
        mpp_exit(1);
      }
      
      mpp_free(arr);  arr = NULL;
    }
  }

  if (mode & mode_collect) {
    // single-word collect test

    // make sure seeds agree
    if (!mpp_equal_long(seed)) {
      mprint(0, 0, "ERROR: seeds disagree (I have %lx)\n", seed);
      mpp_exit(1);
    }
    xors_t rd = xors_init(seed, 0);
    
    btimer_t bt = btimer_init();
    double   total_time = 0.;

    mprint_np(0, 0, "%ld iterations of collect test\n", iter_count);

    for (int64_t k = 0; k < iter_count; ++k) {
      long   *arr    = NULL;
      long    mine   = MY_PROC + (k << 32);
      ssize_t nbytes = PROCS * sizeof(*arr); 

      int root;
      // special cases:
      if      (0 == k)  root = PROCS-1;
      else if (1 == k)  root = 0;
      else              root = xorspp(&rd) % PROCS;

      if (MY_PROC == root) {
        arr = malloc(nbytes);
        if (NULL == arr) {
          mprint(MY_PROC, 0, "ERROR: malloc failed, iteration %ld\n", k);
          mpp_exit(1);
        }
      }
      if (MY_PROC == root)
        memset(arr, 0x5a ^ k, nbytes);

      btimer_update(&bt);
      mpp_buffered_collect(arr, nbytes, &mine, sizeof(mine), root);
      total_time += btimer_update(&bt);
      if (MY_PROC == root) {
        bool ok = true;
        
        for (i = 0; i < PROCS; i++) {
          long expect = i + (k << 32);
          if (arr[i] != expect) {
            mprint(MY_PROC, 0, "ERROR on iter %ld  %016lx != %016lx at index %ld\n",
                   k, arr[i], expect, i);
            ok = false;
          }
        }
        if (!ok)
          mpp_exit(1);
      }
      free(arr);  arr = NULL;  
    }

    double min = mpp_min_double(total_time);
    double max = mpp_max_double(total_time);

    mprint_np(0, 0, "\n");
    mprint_np(0, 0, "%ld collects in %.2f seconds  [min time %.2f]\n", iter_count, max, min);
    mprint_np(0, 0, "aggregate collect rate was %.2f per second\n", iter_count / max);
    mprint_np(0, 0, "\n");
  }

  if (mode & mode_balance) {
    mprint_np(0, 0, "testing balance for %ld iterations on <= %ld words\n", iter_count, data_count);
    
    // make sure seeds agree
    if (!mpp_equal_long(seed)) {
      mprint(0, 0, "ERROR: seeds disagree (I have %lx)\n", seed);
      mpp_exit(1);
    }
    // we need per-PE random:
    xors_t rd = xors_init(seed, MY_PROC);

    long error_sum   = 0;
    long error_count = 0;
    uint64_t *data = mpp_alloc(data_count * sizeof(*data));
    if (NULL == data) {
      mprint(0, 0, "ERROR: alloc failed for balance test\n");
      goto SKIP_BALANCE;
    }

    double max_log = log(data_count);
    double max_sqrt = pow(data_count, 0.5);

    for (int64_t k = 0; k < iter_count; k++) {
      ulong my_count = 0;
      switch (k % 5) {
        case 0:
          my_count = dxorspp(&rd) * data_count;
          break;

        case 1:
          my_count = dxorspp(&rd) * dxorspp(&rd) * data_count;
          break;

        case 2:
          my_count = exp(max_log * dxorspp(&rd));
          break;

        case 3:
          if (MY_PROC == (k % PROCS))
            my_count = data_count;
          else
            my_count = dxorspp(&rd) * data_count;
          break;

        case 4:
          my_count = pow(dxorspp(&rd) * max_sqrt, 2.0);
          break;
      }
      my_count = MIN(my_count, data_count);
      
      if (k < 5) {
        mprint_all(1, "k %ld my_count %8ld\n", k, my_count);
      }
      ulong tot = mpp_accum_long(my_count);
      
      uint64_t sum = 0;
      for (int64_t i = 0; i < my_count; i++) {
        data[i] = xorspp(&rd);
        sum += data[i];
        //mprint(MY_PROC, 1, "before %6ld %016lx\n", i, data[i]);
      }
      uint64_t save_sum = mpp_accum_long(sum);

      my_count = mpp_balance(data, sizeof(*data), data_count, my_count);
      sum = 0;
      for (int64_t i = 0; i < my_count; i++) {
        sum += data[i];
        //mprint(MY_PROC, 1, "after  %6ld %016lx\n", i, data[i]);
      }
      sum = mpp_accum_long(sum);
      if (sum != save_sum)
        error_sum++;
      
      ulong q = tot / PROCS;
      ulong r = tot % PROCS;
      if (MY_PROC < r) {
        if ((q+1) != my_count)
          error_count++;
      }
      else {
        if (q != my_count)
          error_count++;
      }
      if (tot != mpp_accum_long(my_count))
        error_count++;
    }
    
  SKIP_BALANCE:
    mpp_free(data);
    data = NULL;

    error_sum   = mpp_accum_long(error_sum);
    error_count = mpp_accum_long(error_count);
    if (error_sum || error_count)
      mprint_np(0, 0, "ERROR: %ld cksum errors ; %ld count errors\n", error_sum, error_count);
    else
      mprint_np(0, 0, "SUCCESS\n");
    mprint_np(0, 0, "\n");
  }

  if (mode & mode_sendrecv) {
    int64_t  k;
    int32_t *perm = NULL;
    uint64_t sum_recv_count = 0;
    double   sum_t = 0.;

    mprint_np(0, 0, "testing buffered send/recv  %ld iterations on %ld words\n\n",
               iter_count, data_count);
    perm = malloc(PROCS * sizeof(*perm));
    if (NULL == perm) {
      mprint(MY_PROC, 0, "ERROR: malloc for perm failed\n");
      mpp_exit(1);
    }

    // each PE needs the same random involution
    if (!mpp_equal_long(seed)) {
      mprint(0, 0, "ERROR: seeds disagree (I have %lx)\n", seed);
      mpp_exit(1);
    }

    mpp_barrier(1);
    bool ellipsis = false;
    for (k = 0; k < iter_count; k++) {
      uint64_t *dst = NULL;
      uint64_t *src = NULL;

      xors_t rd = xors_init(seed, k);
      if (make_random_involution(perm, PROCS, &rd)) {
        mpp_exit(1);
      }
      
      mpp_barrier(1);

      bool is_sender   = false;
      bool is_receiver = false;

      if (k < 10 || (k+10) >= iter_count) 
        mprint_np(0, 0, "start of iteration %ld\n", k);
      else if (!ellipsis) {
        mprint_np(0, 0, "...\n");
        ellipsis = true;
      }
        
      mprint_np(0, 1, "perm: ");
      for (i = 0; i < PROCS; i++)
        mprint_np(0, 1, " %3d", perm[i]);
      mprint_np(0, 1, "\n");

      // make a somewhat arbitrary decision on who sends vs. receives
      // (if perm[i] == i then we send to ourselves)
      if (MY_PROC <= perm[MY_PROC]) {
        is_sender   = true;
      }
      if (MY_PROC >= perm[MY_PROC]) {
        is_receiver = true;
      }

      int64_t recv_count = 0;
      int64_t send_count = 0;
      
      if (is_sender) {
        // malloc each time to make the test stronger...
        src = malloc(data_count * sizeof(*src));
        if (NULL == src) {
          mprint(MY_PROC, 0, "ERROR: malloc for src[] failed\n");
          mpp_exit(1);
        }
        // fill with structured data
        for (i = 0; i < data_count; i++) {
          src[i]   = MY_PROC;
          src[i] <<= 32;
          src[i]  |= i;
        }
        send_count = data_count * sizeof(*src);
      }

      if (is_receiver) {
        // malloc each time to make the test stronger...
        dst = malloc(data_count * sizeof(*dst));
        if (NULL == dst) {
          mprint(MY_PROC, 0, "ERROR: malloc for dst[] failed\n");
          mpp_exit(1);
        }
        // initialize
        memset(dst, 0xa5, data_count * sizeof(*dst));
      }

      // NOTE: compile-time option here to try
      if (0) {
        if (is_sender && PROCS > 1)
          // have guys send varying amounts of data...
          send_count *= ((MY_PROC + 99) % PROCS) / (double)PROCS;
      }

      if (0) {
        // test non-participating PEs
        if (9==MY_PROC)        perm[9]=-1;
        if (perm[MY_PROC]==9)  perm[MY_PROC]=-1;
      }

      double t = wall();
      recv_count =
        mpp_buffered_send_recv(dst, src,
                                (is_sender) ? send_count : data_count*sizeof(*dst),
                                perm[MY_PROC]);
      sum_t += wall() - t;
      mprint(MY_PROC, 1, "send %d  recv %d  pe %5d  %s%s recv_count %ld  (%ld)\n",
              is_sender, is_receiver, perm[MY_PROC],
              (is_sender & is_receiver)        ? "*" : " ",  // self send/recv
              (is_receiver && recv_count <= 0) ? "+" : " ",  // received nothing
              recv_count, send_count);
      // convert to words
      recv_count /= sizeof(*dst);

      if (!is_receiver && recv_count > 0) {
        mprint(MY_PROC, 0, "ERROR: unexpected receive of %ld words\n", recv_count);
        sleep(1);
        mpp_exit(1);
      }

      sum_recv_count += recv_count;
      
      // did I get what I expected??
      if (is_receiver) {
        for (i = 0; i < recv_count; i++) {
          uint64_t expect;
          
          expect   = perm[MY_PROC];
          expect <<= 32;
          expect  |= i;
          
          uint64_t diff = expect ^ dst[i];
          if (diff) {
            if (diff & _maskr(32))
              mprint(MY_PROC, 0, "%8ld  counter %08lx expected, %08lx found  (diff %08lx)\n",
                      i, expect & _maskr(32), dst[i] & _maskr(32), diff & _maskr(32));
            if (diff >> 32)
              mprint(MY_PROC, 0, "%8ld  PE %6ld expected, %6ld found\n",
                      i, expect >> 32, dst[i] >> 32);
            break;
          }
        }
        if (i < recv_count) {
          mprint(MY_PROC, 0, "ERROR: iter %6ld failed on %8ld of %8ld\n", k, i, recv_count);
          sleep(2);
          mpp_exit(1);
        }
      }

      mpp_barrier(1);
      free(dst);  dst = NULL;
      free(src);  src = NULL;
    }
    mpp_barrier(1);
    sum_t = mpp_max_double(sum_t);
    sum_t = MAX(sum_t, 1.0e-9);

    sum_recv_count = mpp_accum_long(sum_recv_count);
    mprint_np(0, 0, "  total (unidirectional) rate %9.4f GB/sec\n"
               , sum_recv_count*8. / sum_t * 1.0e-9);
    mprint_np(0, 0, "  %ld bytes in %.3f secs\n",
               sum_recv_count*8, sum_t);
    mprint_np(0, 0, "  average of %.1f bytes per PE per iter\n",
               sum_recv_count*8./ (double)PROCS / (double)iter_count);
               
    mprint_np(0, 0, "SUCCESS\n");

    free(perm);  perm = NULL;
  }

  mpp_util_end();
}
