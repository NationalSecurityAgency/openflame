// Define feature-test macros _DEFAULT_SOURCE and _XOPEN_SOURCE suitably to obtain a
// declaration of vfork(). Note that _DEFAULT_SOURCE on its own is a valid condition
// to obtain a vfork() declaration (see vfork(2)) regardless of the value of
// _XOPEN_SOURCE; however, ensure *both* macros have suitable definitions for
// maximum compatibility.
// Do note that Someone on the Internet seems to believe that musl libc's
// vfork() implementation is broken, or at least that was the case in 2019; see
// https://stackoverflow.com/58177815. These gymnastics are present primarily to
// appease musl. There doesn't seem to be enough information to determine
// whether that would affect this application.

// First, a soundness-check: _XOPEN_SOURCE should not be defined at this point
// because this is a front-end executable that this package decides how to
// build. However, if it is, allow the pre-existing definition if the value is
// within the desired range.
#if _XOPEN_SOURCE && (!_XOPEN_SOURCE_EXTENDED || (_XOPEN_SOURCE < 500 || 700 <= _XOPEN_SOURCE))
# error This application source requires 500 <= _XOPEN_SOURCE < 700
#endif
#ifndef _XOPEN_SOURCE
# define _XOPEN_SOURCE 500
#endif
// Define _BSD_SOURCE as well for the benefit of e.g. musl libc, and then define
// _DEFAULT_SOURCE to keep the compiler from complaining about deprecation.
#define _BSD_SOURCE
#define _DEFAULT_SOURCE

#include <ctype.h>
#include <errno.h>
#include <libgen.h>
#include <math.h>
#include <spawn.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char **environ;  // needed for posix_spawn*

enum {
  use_fork, use_vfork, use_spawn
};
#define DEF_FORK_METHOD  use_spawn

//#define ACTIMER_MODULE_NAME do_tasks
//#include <actimer.h>

#include <mpp_utilV4.h>

// we decided we always want robust MIN,MAX
#undef MIN
#undef MAX

// MAX, MIN without multiple evaluations of arguments:
#if defined(__GNUC__) || defined(__clang__)
#  define MIN(a,b)                              \
  ({ typeof (a) _a = (a); typeof (b) _b = (b);  \
    (_a < _b) ? _a : _b; })
#  define MAX(a,b)                              \
  ({ typeof (a) _a = (a); typeof (b) _b = (b);  \
    (_a > _b) ? _a : _b; })
#endif

// macro versions:
#define MIN_CPP(A,B)  (((A)<(B))?(A):(B))
#define MAX_CPP(A,B)  (((A)>(B))?(A):(B))

#define MAX_WORKERS      2048   // this corresponds to max internal fork()s
#define MAX_LINE_LENGTH  512


// read tasks (return 0) else return -1
static int
try_read_task (char *task, char *line)
{
  char *p = line;
  char *q = NULL;

  // terminate line at first '#' (comment), if any
  q = strchr(p, '#');
  if (q)
    *q = '\0';

  // skip initial whitespace
  while (*p && isspace(*p)) {
    ++p;
  }
  // skip comment lines
  if ('#' == *p) {
    return -1;
  }

  if (strlen(p) >= MAX_LINE_LENGTH) {
    mprint(MY_PROC, -1, "WARNING: line is too long (%zd >= %d)\n", strlen(p), MAX_LINE_LENGTH);
    return -1;
  }
  else if (strlen(p) > 0) {
    strcpy(task, p);
    return 0;
  }
  else {
    return -1;
  }
}

static pid_t child[MAX_WORKERS] = {0};

static int
fork_task (char *task, int max_children, int fork_mode)
{
  long child_idx = -1;

  // we need to find an available slot to hold this child, else we wait:
  while (1) {
    // first try to process
    for (int i = 0; i < max_children; ++i)
      if (child[i] > 0) {
        int status = 0;
        pid_t ret = waitpid(child[i], &status, WNOHANG);
        if      (0 == ret) {
          mprint(MY_PROC, 3, "child %ld still running\n", (long)child[i]);
        }
        else if (ret < 0) {
          mprint(MY_PROC, 0, "ERROR: child %ld - %s\n", (long)child[i], strerror(errno));
          child[i] = 0;  // mark as available
        }
        else {
          if (WIFEXITED(status))
            mprint(MY_PROC, (WEXITSTATUS(status)) ? 0 : 1, "processed child with pid %ld ; status was %d\n",
                   (long)child[i], WEXITSTATUS(status));
          else if (WIFSIGNALED(status))
            mprint(MY_PROC, 0, "processed child with pid %ld ; terminated by signal %d\n",
                   (long)child[i], WTERMSIG(status));
          child[i] = 0;  // mark as available
        }
      }

    // look for available slot
    for (int i = 0; i < max_children; ++i) {
      if (0 == child[i]) {
        child_idx = i;
        goto RUN_NEW_CMD;
      }
    }

    // keep trying
    mpp_nanosleep(1.0e7);  // 10 ms
  }

RUN_NEW_CMD:
  mprint(MY_PROC, 2, "starting command: %s\n", task);

  // NOTE: We're using vfork() below because regular fork from a parallel
  // program doesn't work with many oshmem implementations. It isn't
  // completely clear whether vfork() _should_, but it currently seems to.
  // vfork() does have extreme requirements on use - we are not allowed to
  // do basically anything between vfork and exec, so go ahead and build
  // up all the arg lists we need.
  //
  // NOTE: updated to allow use of posix_spawnp which seems to work well and
  // is more portable.

  // form argv[]
  const int max_args = 32;
  char *argv[1+max_args];

  char *taskdup = strdup(task);
  char *taskp   = taskdup;

  {
    int i = 0;
    for (; i < max_args; ++i) {
      if (NULL == (argv[i] = strtok(taskp, " \t\n")))
        // done
        break;
      // tell strtok to keep going
      taskp = NULL;
    }
    for (; i < max_args; ++i) {
      argv[i] = NULL;
    }
  }

  mprint(MY_PROC, 3, "argv[0]: %s\n", argv[0]);

  pid_t pid = 0;
  switch (fork_mode) {
    case use_fork:
    case use_vfork:
      pid = (use_fork == fork_mode) ? fork() : vfork();
      if (pid < 0) {
        mprint(MY_PROC, 0, "ERROR: %sfork() failed - %s\n",
               (use_fork == fork_mode) ? "" : "v", strerror(errno));
        mpp_exit(1);
      }
      if (0 == pid) {
        // child
        execvp(argv[0], argv);
        // NOTE: In a vfork child, the _only_ function we're allowed to call
        // other than exec* is _exit(). We can't even printf() that exec failed.
        _exit(1);
      }
      break;
      
    case use_spawn:
      if (posix_spawnp(&pid, argv[0], NULL, NULL, argv, environ)) {
        mprint(MY_PROC, 0, "ERROR: posix_spawnp failed - %s\n", strerror(errno));
        mpp_exit(1);
      }
      break;
      
    default:
      mpp_exit(1);
  }

  // parent
  free(taskdup);
  mpp_assert(0 <= child_idx && child_idx < MAX_WORKERS);
  child[child_idx] = pid;  // save pid

  return 0;
}

static void
wait_for_all_tasks (int max_children)
{
  while (1) {
    int alive_count = 0;

    // try to consume
    for (int i = 0; i < max_children; ++i) {
      if (child[i] > 0) {
        int status = 0;
        pid_t ret = waitpid(child[i], &status, WNOHANG);
        if      (0 == ret) {
          mprint(MY_PROC, 3, "child %ld still running\n", (long)child[i]);
          ++alive_count;
        }
        else if (ret < 0) {
          mprint(MY_PROC, 0, "ERROR: child %ld - %s\n", (long)child[i], strerror(errno));
          child[i] = 0;  // mark as available
        }
        else {
          if (WIFEXITED(status))
            mprint(MY_PROC, (WEXITSTATUS(status)) ? 0 : 1, "processed child with pid %ld ; status was %d\n",
                   (long)child[i], WEXITSTATUS(status));
          else if (WIFSIGNALED(status))
            mprint(MY_PROC, 0, "processed child with pid %ld ; terminated by signal %d\n",
                   (long)child[i], WTERMSIG(status));
          child[i] = 0;  // mark as available
        }
      }
    }

    if (0 == alive_count) {
      return;  // all processed
    }

    // keep trying
    mpp_nanosleep(1.0e6);  // 1 ms
  }
}

static int
process_tasks (char *path, int num_workers, int fork_mode)
{
  int ret = 0;

  const int leader  = 0;
  long  alloc_tasks = 0;   // allocated space for this many tasks
  long  num_tasks   = 0;   // actual tasks

  char (*tasks)[MAX_LINE_LENGTH] = NULL;

  num_workers = MAX(num_workers, 1);
  num_workers = MIN(num_workers, MAX_WORKERS);

  // main will read everything
  if (leader == MY_PROC) {
    char buf[MAX_LINE_LENGTH] = {0};
    
    FILE *fp = fopen(path, "r");
    if (NULL == fp) {
      num_tasks = -1;
      goto AFTER_IO;
    }
    
    while (0 == feof(fp) && fgets(buf, sizeof(buf), fp)) {
      // first make sure we have space:
      if (alloc_tasks <= num_tasks) {
        alloc_tasks = MAX(num_tasks + 32, 1.5 * alloc_tasks);
        mprint(0, 0, "(re)allocating space for %ld tasks\n", alloc_tasks);
        tasks = (char (*)[MAX_LINE_LENGTH]) realloc(tasks, alloc_tasks * MAX_LINE_LENGTH);
        if (NULL == tasks) {
          mprint(MY_PROC, 0, "realloc for %ld tasks failed\n", alloc_tasks);
          mpp_exit(1);
        }
      }
      if (0 == try_read_task(&tasks[num_tasks][0], buf)) {
        ++num_tasks;
      }
    }
    if (fclose(fp) < 0) {
      mprint(MY_PROC, 0, "WARNING: fclose returned %s\n", strerror(errno));
    }
  }
  
 AFTER_IO:
  num_tasks = mpp_accum_long(num_tasks);
  if (num_tasks <= 0) {
    mprint(0, 0, "num_tasks (%ld) is invalid\n", num_tasks);
    ret = -1;
    goto DONE;
  }
      
  mprint(0, 0, "%ld PEs with %d workers per PE for %ld tasks\n", PROCS, num_workers, num_tasks);

  // allocate space and broadcast jobs to everyone
  if (alloc_tasks <= 0) {
    alloc_tasks = num_tasks;
    tasks = (char (*)[MAX_LINE_LENGTH]) malloc(alloc_tasks * MAX_LINE_LENGTH);
    if (NULL == tasks) {
      mprint(MY_PROC, 0, "malloc for %ld tasks failed\n", alloc_tasks);
      mpp_exit(1);
    }
  }
  mpp_buffered_broadcastmem(tasks, num_tasks * MAX_LINE_LENGTH, leader);

  if (0) {
    for (long i = 0; i < num_tasks; i++)
      mprint(PROCS-1, 0, "%5ld  %s", i, tasks[i]);
  }

  static long job = 0;  // symmetry required
  while (1) {
    // do an atomic add of 1
    long my_job = mpp_long_fadd(&job, 1, leader);

    if (0 <= my_job && my_job < num_tasks) {
      fork_task(&tasks[my_job][0], num_workers, fork_mode);
    }
    else {
      // done
      break;
    }
  }

 DONE:
  wait_for_all_tasks(num_workers);

  // cleanup
  free(tasks);
  tasks = NULL;

  return ret;
}

int
main (int argc, char *argv[])
{
  int   num_workers = 1;
  char *path        = NULL;
  int   fork_mode   = DEF_FORK_METHOD;

  // TODO: look for some SLURM vars
  
  argc = mpp_util_init(argc, argv, mpp_init_null(0));

  {
    int opt;

    while ((opt = getopt(argc, argv, "f:n:v:h")) >= 0) {
      switch (opt) {
      case 'f':
        path = optarg;
        break;

      case 'n':
        num_workers = atoi(optarg);
        break;

      case 'v':
        fork_mode = atoi(optarg);
        break;

      case 'h':
        goto USAGE;
        break;
        
      default:
      USAGE:
        mprint_np(0, 0,
                  "Usage:\t%s -f filename <args>\n"
                  "\t-n workers   workers per PE (default %d)\n"
                  "\t-v <int>     0 -> fork(); 1 -> vfork(); 2 -> posix_spawn (default %d)\n"
                  "\t-h           print usage\n"
                  "\t\n"
                  , basename(argv[0]), num_workers, DEF_FORK_METHOD);
        // print MPP options and exit<-true
        mpp_usage(true);
      }
    }
  }  
  
  if (NULL == path) {
    mprint(0, 0, "ERROR: filename is required!\n");
    goto USAGE;
  }
  process_tasks(path, num_workers, fork_mode);

  mprint(0, 0, "DONE\n");
  mpp_util_end();  // this exits
}
