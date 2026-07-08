#include <inttypes.h>
#include <stdio.h>
#include "mfile.h"

int
main(int argc, char *argv[])
{
  mfile_t *mf;

  if (mfile_open(&mf, argv[1], MFILE_READ_ONLY)) {
    fprintf(stderr, "ERROR> %s\n", mfile_error(mf));
    return 1;
  }

  fprintf(stdout, "file size: %zu\n", mfile_file_size(mf));

  if (mfile_close(mf)) {
    fprintf(stderr, "ERROR> %s\n", mfile_error(mf));
    return 1;
  }

  return 0;
}
