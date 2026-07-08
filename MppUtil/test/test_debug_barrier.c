#include <mpp_utilV4.h>
#include <string.h>

static void print_usage(char *argv[]) {
  mprint(0, 0, "Usage: %s [0-4]\n", argv[0]);
  mprint(0, 0, "Runs the given test command:\n");
  mprint(0, 0, "  0: All PEs call debug barrier from the same point in code\n");
  mprint(0, 0, "  1: PE 1 calls debug barrier, other PEs call debug barrier from a different location\n");
  mprint(0, 0, "  2: PEs 1-8 call debug barrier, other PEs call debug barrier from a different location\n");
  mprint(0, 0, "  3: PE 1 calls debug barrier, other PEs call non-debug barrier\n");
  mprint(0, 0, "  4: PEs 1-8 call debug barrier, other PEs call non-debug barrier\n");
  mpp_util_end();
}

int main(int argc, char *argv[]) {
  int fake_argc = 3;
  char *fake_argv[] = { argv[0], "--mpp_debug", "1" };
  mpp_util_init(fake_argc, fake_argv, mpp_init_null(0));

  if ((argc != 2) || (strlen(argv[1]) != 1)) {
    print_usage(argv);
  }

  switch (argv[1][0]) {
    case '0':
      mpp_barrier(1);
      break;
    case '1':
      if (MY_PROC == 1) {
        mpp_barrier(1);
      } else {
        mpp_barrier(1);
      }
      // should not get here
      break;
    case '2':
      if ((1 <= MY_PROC) && (MY_PROC <= 8)) {
        mpp_barrier(1);
      } else {
        mpp_barrier(1);
      }
      break;
    case '3':
      if (MY_PROC == 1) {
        mpp_barrier(1);
      } else {
        mpp_barrier(0);
        mpp_barrier(0);
      }
    case '4':
      if ((1 <= MY_PROC) && (MY_PROC <= 8)) {
        mpp_barrier(1);
      } else {
        mpp_barrier(0);
        mpp_barrier(0);
      }
      break;
    default:
      print_usage(argv);
  }

  mpp_util_end();
}
