#include <ctype.h>
#include <errno.h>
#include <libgen.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#include <micro64.h>
#include <bitops.h>

#define ACTIMER_MODULE_NAME alltoall
#include <actimer.h>

#include <mpp_utilV4.h>
#include <mpp_utilV4_profile.h>

enum test_e {
  A2A, A2AV_SIMPLE
};

#ifndef MAX
#define MAX(A,B)  (((A)>(B))?(A):(B))
#endif
#ifndef MIN
#define MIN(A,B)  (((A)<(B))?(A):(B))
#endif

static int64_t
get_amount      (const char *str)
{
  long double  val;
  int          pos;
  int64_t      ret;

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
      case 'p':  val *= mul;
      case 't':  val *= mul;
      case 'g':  val *= mul;
      case 'm':  val *= mul;
      case 'k':  val *= mul;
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

enum timers_e { tm_setup, tm_autotune, tm_a2a, tm_a2av_simple, tm_check };

int do_a2a_test (mpp_alltoall_t *a2a, enum test_e test, long total_words, long n_iter,
                 ulong seed, bool autotune, ulong allowed_patterns, ulong allowed_p2p,
                 double timeout, long chunk_nbytes, long barrier_period)

{
  long   i;
  long   k;
  long   n_err            = 0;
  size_t global_sum_bytes = 0;  // global sum of all real data bytes transferred 

  enum timers_e this_timer = tm_a2a;

#define NWORDS 500000
  static long buf[2][NWORDS];
  long *dst  = NULL;
  long *src  = NULL;
  void *sbuf = NULL;
  void *vbuf = NULL;

  total_words = PROCS * (total_words / PROCS);  // round _down_
  if (total_words <= 0)
    return -1;

  mprint(0, 0, "patts %04lx  seed %016lx  total_words %10ld  n_iter %4ld\n",
          allowed_patterns, seed, total_words, n_iter);

  if (total_words <= NWORDS) {
    mprint(0, 0, "\n*** using static allocation of %d words ***\n\n", NWORDS);
    dst = &buf[0][0];
    src = &buf[1][0];
  }
  else {
    size_t n_bytes = 2*total_words*sizeof(long);
    
    mprint(0, 0, "\n*** doing mpp_alloc of %.4f MB ***\n\n", n_bytes*1.0e-6);
    sbuf = mpp_alloc(n_bytes);
    if (NULL == sbuf) {
      mprint(0, 0, "shmalloc failed!!!\n");
      n_err++;
    }
    n_err = mpp_accum_long(n_err);
    if (n_err > 0)
      goto DONE;

    dst = sbuf;
    src = &dst[total_words];
  }

  {
    long rem_pe;
    long words_per_bin = total_words / PROCS;
    
    if (autotune) {
      actimer_start(tm_autotune, 0);
      mpp_alltoall_tune(a2a, dst, src, words_per_bin * sizeof(*dst),
                         allowed_patterns, allowed_p2p, timeout); 
      
      actimer_stop(tm_autotune, 0, 0);
      mpp_profile_flush();
    }
    
    switch (test) {
    case A2A:
      this_timer = tm_a2a;

      actimer_start(tm_setup, 0);
      for (rem_pe = 0; rem_pe < PROCS; rem_pe++) {
        for (i = 0; i < words_per_bin; i++)
          src[rem_pe * words_per_bin + i] = seed ^ MY_PROC ^ (rem_pe << 32) ^ i;
      }
      actimer_stop(tm_setup, 0, total_words);
      mpp_barrier(1);
      mprint(0, 0, "done with setup\n");
      
      for (k = 0; k < n_iter; k++) {
        // do alltoall
        actimer_start(tm_a2a, 0);
        
        double t = wall();
        i = mpp_alltoall(a2a, dst, src, words_per_bin * sizeof(*dst));
        if (i) {
          mprint(MY_PROC, 0, "ERROR(%ld) from mpp_alltoall\n", i);
          mpp_exit(1);
        }
        actimer_stop(tm_a2a, 0, total_words * sizeof(long));
        t = wall() - t;
        // take max time over PEs
        t = mpp_max_double(t);
        if (t > 0.) {
          mprint(0, 0, "%8.3f GB/sec  %6.2f secs\n",
                 total_words*PROCS*sizeof(long)/t*1.0e-9, t);
        }
        global_sum_bytes += total_words*PROCS*sizeof(long);
      }
      // end alltoall
        
      {
        long rem_pe;
        long words_per_bin = total_words / PROCS;
        
        // do check
        actimer_start(tm_check, 0);
        
        n_err = 0;
        for (rem_pe = 0; rem_pe < PROCS; rem_pe++) {
          ulong x = seed ^ rem_pe ^ (MY_PROC << 32);
          
          for (i = 0; i < words_per_bin; i++)
            if (dst[rem_pe * words_per_bin + i] != (x ^ i)) {
              n_err++;
              if (n_err < 20)
                mprint(MY_PROC, 0, "%8ld  x^i %016lx != dst %016lx\n",
                        rem_pe * words_per_bin + i, x^i, dst[rem_pe * words_per_bin + i]);
            }
        }
        if (n_err > 0)
          mprint(MY_PROC, 0, "ERROR: %ld mismatches after mpp_alltoall\n", n_err);
        n_err = mpp_accum_long(n_err);
        
        memset(dst, 0, total_words*sizeof(long));
        mpp_barrier(1);
        actimer_stop(tm_check, 0, total_words);
        if (n_err > 0) {
          mprint(0, 0, "FAILED!!!\n");
          goto DONE;
        }
      }
      break;
     
    case A2AV_SIMPLE:
      {
        this_timer = tm_a2av_simple;

        brand_t br;
        size_t *dst_sizes = NULL;
        size_t *src_sizes = NULL;
        
        // TODO: we want to check all three...
        enum a2a_order dst_order = MPP_A2A_BINNED;
        //enum a2a_order dst_order = MPP_A2A_COMPRESSED;
        //enum a2a_order dst_order = MPP_A2A_REPACKED;

        if (NULL == vbuf) {
          size_t n_bytes = 2*PROCS*sizeof(*dst_sizes);
          
          mprint(0, 0, "\n*** doing shmaloc of %.4f MB ***\n\n", n_bytes*1.0e-6);
          vbuf = mpp_alloc(n_bytes);
          if (NULL == vbuf) {
            mprint(0, 0, "shmalloc failed!!!\n");
            n_err++;
          }
          n_err = mpp_accum_long(n_err);
          if (n_err > 0)
            goto DONE;
          
          dst_sizes = vbuf;
          src_sizes = &dst_sizes[PROCS];
        }

        actimer_start(tm_setup, 0);
        // send each guy c*words_per_bin where c in [0.4, 0.9)
        brand_init(&br, seed + MY_PROC);

        size_t accum_word_count  = 0;
        size_t global_word_count = 0;
        long   global_data_sum   = 0;
        for (rem_pe = 0; rem_pe < PROCS; rem_pe++) {
          long   *bin   = &src[rem_pe * words_per_bin];
          ulong   seed2 = brand(&br);
          brand_t br2;

          size_t  word_count = 0;
          
          // first two words are special: 0 -> word_count, 1 -> seed
          word_count = 2 + (0.4 + 0.5 * dbrand(&br)) * words_per_bin;
          word_count = MIN(word_count, words_per_bin);

          src_sizes[rem_pe] = word_count * sizeof(*src);

          brand_init(&br2, seed2);
          i = 0;
          bin[i++] = word_count;
          bin[i++] = seed2;
          for (; i < word_count; i++)
            bin[i] = brand(&br2);
          accum_word_count += word_count;
          for (; i < words_per_bin; i++)
            // fill with complement of brand:
            bin[i] = ~brand(&br2);

          for (i = 0; i < word_count; i++)
            global_data_sum += bin[i];
        }
        
        global_word_count = mpp_accum_long(accum_word_count);
        global_data_sum   = mpp_accum_long(global_data_sum );

        actimer_stop(tm_setup, 0, accum_word_count);
        mpp_barrier(1);
        mprint(0, 0, "done with setup (dst_order %d)\n", dst_order);

        for (k = 0; k < n_iter; k++) {
        // do alltoallv
          actimer_start(tm_a2av_simple, 0);
        
          double t = wall();
          i = mpp_alltoallv_simple(a2a, dst, dst_sizes, words_per_bin * sizeof(*dst),
                                    dst_order, src, src_sizes);
          if (i) {
            mprint(MY_PROC, 0, "ERROR(%ld) from mpp_alltoallv_simple\n", i);
            mpp_exit(1);
          }
          actimer_stop(tm_a2av_simple, 0, accum_word_count * sizeof(long));
          t = wall() - t;
          // take max time over PEs
          t = mpp_max_double(t);
          if (t > 0.) {
            mprint(0, 0, "%8.3f GB/sec  %6.2f secs\n",
                   global_word_count*sizeof(long)/t*1.0e-9, t);
          }
          global_sum_bytes += global_word_count*sizeof(long);
        }
        // end alltoall

        {
          // do some checking
          size_t final_count = 0;
          long   final_sum   = 0;
          long  *bin         = NULL;
          size_t word_count  = 0;

          actimer_start(tm_check, 0);

          bin = &dst[0];
          for (rem_pe = 0; rem_pe < PROCS; rem_pe++) {
            word_count = dst_sizes[rem_pe] / sizeof(*dst);
            // we are working to compute sum of count of data received by all PEs
            final_count += word_count;

            for (i = 0; i < word_count; i++)
              // we are working to compute sum of data received by all PEs (crude checksum)
              final_sum += bin[i];
            // jump to next bin
            bin += (dst_order == MPP_A2A_BINNED) ?
              words_per_bin :   // increment by full bin size
              word_count;       // increment by items occupied
          }
          // check final count
          final_count = mpp_accum_long(final_count);
          if (global_word_count != final_count) {
            mprint(0, 0, "ERROR: expected %zd total words, computed %zd\n",
                    global_word_count, final_count);
            n_err++;
          }
          // check final (data) sum
          final_sum = mpp_accum_long(final_sum);
          if (global_data_sum != final_sum) {
            mprint(0, 0, "ERROR: expected %016lx != %016lx (diff %016lx)\n",
                    global_data_sum, final_sum, global_data_sum - final_sum);
            n_err++;
          }
          n_err = mpp_accum_long(n_err);
          if (n_err > 0)
            goto AFTER_DETAILED;

          if (dst_order == MPP_A2A_REPACKED)
            // permuted order, so cannot check each item
            goto AFTER_DETAILED;

          bin = &dst[0];
          for (rem_pe = 0; rem_pe < PROCS; rem_pe++) {
            ulong   seed3       = 0;
            size_t  check_count = 0;
            brand_t br3;

            word_count = dst_sizes[rem_pe] / sizeof(*dst);
            // first two words are special: 0 -> word_count, 1 -> seed

            i = 0;
            check_count = bin[i++];
            seed3       = bin[i++];
            if (word_count != check_count) {
              mprint(MY_PROC, 0, "ERROR: dst_sizes[%ld] gives %ld items != %ld\n",
                      rem_pe, word_count, check_count);
              n_err++;
              break;
            }
            brand_init(&br3, seed3);
            for (; i < word_count; i++) {
              ulong x = brand(&br3);
              if (x != bin[i]) {
                mprint(MY_PROC, 0, "ERROR: bin[%ld][%ld] = %016lx  expected %016lx  diff %016lx\n",
                        rem_pe, i, bin[i], x, bin[i] ^ x);
                n_err++;
                break;
              }
            }

            // jump to next bin
            bin += (dst_order == MPP_A2A_BINNED) ?
              words_per_bin :   // increment by full bin size
              word_count;       // increment by items occupied
          }
          n_err = mpp_accum_long(n_err);

        AFTER_DETAILED:
          memset(dst, 0, total_words*sizeof(long));
          mpp_barrier(1);
          actimer_stop(tm_check, 0, total_words);
          if (n_err > 0) {
            mprint(0, 0, "FAILED!!!\n");
            goto DONE;
          }
        }
      }
      break;
        
    default:
      mprint(0, 0, "bogus case - %d\n", test);
      sleep(1);
      mpp_exit(1);
    }
  }

 DONE:
  // report GB/sec
  {
    double sec = actimer_get_time(this_timer) * actimer_measure_tick(0);
    sec = MAX(sec, 1.0e-9);

    mprint_np(0, 0, "%s\n", mpp_alltoall_info(a2a));
    mprint(0, 0, "%8.3f GB/sec (%6.2f secs) %s\n",
            global_sum_bytes*1.0e-9/sec, sec, (0==n_err) ? "SUCCESS" : "FAILURE");
  }

  if (NULL != sbuf) {
    mpp_free(sbuf);
    sbuf = NULL;
  }
  if (NULL != vbuf) {
    mpp_free(vbuf);
    vbuf = NULL;
  }

  return n_err;
}

int main (int argc, char *argv[])

{
  long   n_word    = -1;
  long   n_iter    = 4;
  bool   autotune  = true;
  double timeout   = 0.;
  ulong  seed      = 0x0;

  long  barrier_period   = 0;
  long  chunk_nbytes     = 0;
  ulong allowed_patterns = 0x0;
  ulong allowed_p2p      = MPP_A2A_ANYP2P;

  argc = mpp_util_init(argc, argv, mpp_init_null(0));

  if (mprint_get_level() < 1) 
    mprint(0, 0, "\nNOTE-- you probably want to set verbosity to >= 1\n\n");

  if      (PROCS >= 10000)  timeout = 150.;
  else if (PROCS >=  1000)  timeout =  90.;
  else                      timeout =  60.;

  seed = mpp_get_seed();         // per-PE seed
  seed = mpp_accum_long(seed);  // now all have same random seed

  {
    int opt;

    while ((opt = getopt(argc, argv, "n:i:a:t:c:p:d:b:s:h")) >= 0) {
      switch (opt) {
      case 'n':  n_word = get_amount(optarg);
        break;

      case 'i':  n_iter = get_amount(optarg);
        break;

      case 'a':  autotune = atol(optarg);
        break;

      case 't':  timeout = atof(optarg);
        break;

      case 'c':  allowed_patterns = strtoul(optarg, NULL, 16);
        break;

      case 'p':  allowed_p2p = strtoul(optarg, NULL, 16);
        break;

      case 'd':  barrier_period = get_amount(optarg);
        break;

      case 'b':  chunk_nbytes = get_amount(optarg);
        break;

      case 's':  seed = strtoul(optarg, NULL, 16);
        break;

      case 'h':
        goto USAGE;
        break;

      default:
      USAGE:
        mprint_np(0, 0, "Usage:\t%s <args>\n", basename(argv[0]));
        mprint_np(0, 0, "\t-n n_word    total (input) words (on each PE) per all-to-all [S]\n");
        mprint_np(0, 0, "\t-i n_iter    repeat this many times [S]\n");
        mprint_np(0, 0, "\t-a autotune  0=off, 1=on\n");
        mprint_np(0, 0, "\t-t timeout   timeout in seconds for auto-tuning\n");
        mprint_np(0, 0, "\t-c patterns  mask of allowed communication patterns(hex)\n");
        mprint_np(0, 0, "\t-p p2p       mask of allowed point-to-point comms(hex)\n");
        mprint_np(0, 0, "\t-d period    period between barriers in all-to-all [S]\n");
        mprint_np(0, 0, "\t-b bytes     chunks size of individual transfers [S]\n");
        mprint_np(0, 0, "\t-s seed      PRNG seed in hex\n");
        mprint_np(0, 0, "\t-h           print usage\n");
        mprint_np(0, 0, "\t\n");
        mprint_np(0, 0, "\tNote: default patterns are %x\n", MPP_A2A_GOODPATT);
        mprint_np(0, 0, "\t\n");
        mprint_np(0, 0, "\t[S] means we accept suffixes - k, m, g, t, p for 1024^x\n");
        mprint_np(0, 0, "\t                               K, M, G, T, P for 1000^x\n");

        // print MPP options and exit<-true
        mpp_usage(true);
      }
    }
  }

  if (n_word <= 0) {
    mprint_np(0, 0, "(at least) n_word must be set!\n\n");
    goto USAGE;
  }

  // create the a2a
  mpp_alltoall_t *a2a = mpp_alltoall_create(0);  // verbosity
  if (NULL == a2a) {
    mprint(0, 0, "ERROR: create failed!\n");
    goto DONE;
  }

  // init the a2a
  int ret = mpp_alltoall_init(a2a,
                               allowed_patterns,
                               allowed_p2p,
                               chunk_nbytes,
                               barrier_period,
                               0);  // reserved for the future
  if (ret < 0) {
    mprint(MY_PROC, 0, "failure in init (ret %d)\n", ret);
    goto DONE;
  }

  mprint_np(0, 0, "\n\ttesting mpp_alltoall()\n\n");
  do_a2a_test(a2a, A2A, n_word, n_iter, seed, autotune,
               allowed_patterns, allowed_p2p, timeout,
               chunk_nbytes, barrier_period);


  // now do mpp_alltoallv_simple and re-use the tuning (in a2a) from above
#ifdef MPP_USE_MPI
  mprint(0, 0, "WARNING: skipping MPI case of A2AV_SIMPLE - not yet implemented\n");

#else
  mprint_np(0, 0, "\n\ttesting mpp_alltoallv_simple()\n\n");
  do_a2a_test(a2a, A2AV_SIMPLE, n_word, n_iter, seed, 0,
               allowed_patterns, allowed_p2p, timeout,
               chunk_nbytes, barrier_period);

#endif

  if (NULL != a2a) {
    ret = mpp_alltoall_destroy(a2a);
    if (ret)
      mprint(MY_PROC, 0, "WARNING: destroy returned %d\n", ret);
    a2a = NULL;
  }
  
 DONE:
  mprint(0, 0, "DONE\n");
  mpp_util_end();  // this exits
}
