// mpp4 is part of openflame and is probably already loaded for you
//   if not try one of these:
// % module load openflame
//   if that fails try:  
// % module load ca/openflame

// sgi mpt (old IB cluster): 
// gcc -pthread -std=gnu99 -g -O2 -Wall -o test_fork test_fork.c $COMM_LDFLAGS -lmpp_utilV4 -lactimer -lm -lsma -lmpi
// result: children dump core on canopic wait returns status 139

// cray mpp:
// cc -pthread -std=gnu11 -g -O2 -Wall -o test_fork test_fork.c -lmpp_utilV4 -lactimer -lm
// works fine

// newer IB cluster (sugar):
// gcc -pthread -std=gnu99 -g -O2 -Wall -o test_fork test_fork.c $COMM_LDFLAGS -lmpp_utilV4 -lactimer -lm -loshmem
// result: children dump core on canopic wait returns status 139

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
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
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <bitops.h>
#include <mpp_utilV4.h>

int
main (int argc, char *argv[])
{
  argc = mpp_util_init(argc, argv, NULL);

  pid_t pid = fork();
  if (pid < 0) {
    mprint(MY_PROC, 0, "ERROR: fork failed\n");
    mpp_exit(1);
  }
  if (0 == pid) {  // child
    sleep(1);
    printf("hi from a child with pid %ld\n", (long)getpid());
    fflush(stdout);
    sleep(1);
    exit(0);
  }
  if (pid > 0) {
    mprint(MY_PROC, 0, "hi from parent of %ld\n", (long)pid);
    int status = 0;
    pid_t child = wait(&status);
    if      (WIFEXITED(status))
      mprint(MY_PROC, 0, "wait for child %ld yields status %d\n",
             (long)child, WEXITSTATUS(status));
    else if (WIFSIGNALED(status))
      mprint(MY_PROC, 0, "child %ld terminated by signal %d\n",
             (long)child, WTERMSIG(status));
    else
      mprint(MY_PROC, 0, "WARNING: child %ld yields raw status %d\n",
             (long)child, status);
  }
  mpp_barrier(1);

  mprint_set_filter(NULL);  // quiet output
  mpp_util_end();
}

