#include <errno.h>
#include <inttypes.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/time.h>
#include <time.h>

#include <bitops.h>
#include <mpp_utilV4.h>

#include "mpp_utilV4_private.h" // for SHMEM_{VERSION, SPEC}
#include "config.h"


int  do_shmem_test       (void)

{
  ulong seed;
  brand_t br;

  seed = mpp_get_seed();         // per-PE seed
  seed = mpp_accum_long(seed);  // now all have same random seed
  brand_init(&br, seed);

#if MPP_USE_SHMEM
  long i;
  int the_pe;
  the_pe = brand(&br) % PROCS;

  mprint(the_pe, 0, "I will set eureka...\n");
  
  static volatile long event=0;

  while (0 == event) {
    // sleep(~1ms)
    select(0, NULL, NULL, NULL, &(struct timeval){ .tv_sec = 0, .tv_usec = 1000});
    if (MY_PROC == the_pe) {
      long one=1;

      sleep(1);
      mprint(MY_PROC, 0, "starting notify...\n");
      for (i = 0; i < PROCS; i++)
        // update to '1' on all PEs
        mpp_put((long *)&event, &one, 1, i);
      mprint(MY_PROC, 0, "I completed the notify...\n");
    }
  }
  if ((0 == MY_PROC) || (the_pe == MY_PROC)) {
    mprint(MY_PROC, 0, "I finished the test...\n");
  }

  mpp_barrier(1);
  mprint_np(0, 0, "\nSUCCESS\n\n");
#endif

  return 0;
}

int main (int argc, char *argv[])

{
  int ret=0, mode, my_proc=0, procs=1;
  char *val;
  double t;

  if (NULL != (val = getenv("SLURM_PROCID")))
    my_proc = atol(val);
  if (NULL != (val = getenv("SLURM_NTASKS")))
    procs   = atol(val);

  // 0 -> just exit
  // 1 -> shmem_init
  // 2 -> shmem_init and circular shift
  // 3 -> shmem_init and full warmup
  // 4 -> mpp_util_init (and full warmup)

  if (argc < 2) {
  USAGE:
    if (0 == my_proc) {
      printf("Usage:\t%s mode\n", argv[0]);
      printf("\t0 -> just exit\n");
#if   defined(MPP_USE_SHMEM)
      printf("\t1 -> shmem_init\n");
      printf("\t2 -> shmem_init and circular shift (puts)\n");
      printf("\t3 -> shmem_init and full warmup (all-to-all)\n");

#elif defined(MPP_USE_MPI)
      printf("\t1 -> MPI_Init\n");
      printf("\t2 -> MPI_Init\n");
      printf("\t3 -> MPI_Init\n");

#endif
      printf("\t4 -> mpp_util_init and full warmup\n");
      printf("\t5 -> mpp_util_init, full warmup, plus short Shmem test\n");
      printf("\t\n");
    }
    sleep(1);
    exit(0);
  }

  mode = atol(argv[1]);

  if ((procs > 1) && (0 == my_proc)) {
    printf("in main...\n");
    fflush(stdout);
  }

  bool xxx_init_p=false;
  bool mpp_init_p=false;

  t = wall();
  switch (mode) {
  case 0:
    if (0 == my_proc)  printf("exit\n");
    break;

  case 1:
  case 2:
  case 3:
#if   defined(MPP_USE_SHMEM)
#if SHMEM_VERSION >= SHMEM_SPEC(1,2)
    shmem_init();
#else
    start_pes(0);
#endif
    
    my_proc = shmem_my_pe();
    procs   = shmem_n_pes();

    if (0 == my_proc)  printf("shmem_init... ");
    
#elif defined(MPP_USE_MPI)
    MPI_Init     (&argc, &argv);
    MPI_Comm_rank(MPI_COMM_WORLD, &my_proc);
    MPI_Comm_size(MPI_COMM_WORLD, &procs  );

    if (0 == my_proc)  printf("MPI_Init... ");
#endif

    xxx_init_p = true;

    if      (2 == mode) {
#if   defined(MPP_USE_SHMEM)
      static long dst;
      long src = my_proc;
      if (0 == my_proc)  printf("+ shift...");
      shmem_long_put(&dst, &src, 1, (my_proc+1) % procs);
#endif
    }
    else if (3 == mode) {
#if   defined(MPP_USE_SHMEM)
      static long dst;
      long src = my_proc;
      if (0 == my_proc)  printf("+ all-to-all...");
      for (int i = 0; i < procs; i++)
        shmem_long_put(&dst, &src, 1, (my_proc+i) % procs);
#endif
    }

    break;

  case 4:
  case 5:
    argc = mpp_util_init(argc, argv, NULL);
    my_proc = MY_PROC;
    procs   = PROCS;

    if (0 == my_proc)  printf("mpp_util_init + warmup...");
    mpp_init_p = true;

    break;

  default:
    goto USAGE;
    break;
  }
  if (0 == my_proc) {
    printf("\n");
    fflush(stdout);
  }

  if (mode >= 5) {
    do_shmem_test();
  }

  // finally, test some resource limits
  {
    struct rlimit rlim;

    if (getrlimit(RLIMIT_FSIZE, &rlim)) {
      printf("ERROR: getrlimit failed: %s\n", strerror(errno));
    }
    else if ((0 == my_proc) || ((procs-1) == my_proc)) {
      printf("PE %4d soft limit %lu  hard limit %lu\n", my_proc, rlim.rlim_cur, rlim.rlim_max);
    }
  }

  if (true == xxx_init_p) {
#if   defined(MPP_USE_SHMEM)

#if SHMEM_VERSION >= SHMEM_SPEC(1,2)
    shmem_finalize();
#else
    shmem_barrier_all();
#endif

#elif defined(MPP_USE_MPI)
    MPI_Barrier(MPI_COMM_WORLD);
    MPI_Finalize();

#endif
  }
  else if (true == mpp_init_p) {
    ret = mpp_util_fin();
  }

  t = wall() - t;
  if (0 == my_proc) {
    char *val = getenv("SLURM_NODELIST");

    printf("%6.2f secs", t);
    if (NULL != val)
      printf("  nodes %s", val);
    printf("\n");
  }

  return ret;
}
