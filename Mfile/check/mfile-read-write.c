#include <inttypes.h>
#include <stdio.h>
#include "mfile.h"

int
main(int argc, char *argv[])
{
  mfile_t *mf;

  if (mfile_open(&mf, argv[1], MFILE_READ_WRITE)) {
    fprintf(stderr, "ERROR> %s\n", mfile_error(mf));
    return 1;
  }

  uint8_t *data = mfile_address(mf, sizeof(uint8_t));

  fprintf(stdout, "%02x %02x\n", data[0], data[1]);

  data[0] = 0x12;
  data[1] = 0x34;

  if (mfile_close(mf)) {
    fprintf(stderr, "ERROR> %s\n", mfile_error(mf));
    return 1;
  }

  if (mfile_open(&mf, argv[1], MFILE_READ_ONLY)) {
    fprintf(stderr, "ERROR> %s\n", mfile_error(mf));
    return 1;
  }

  data = mfile_address(mf, sizeof(uint8_t));

  fprintf(stdout, "%02x %02x\n", data[0], data[1]);

  data[0] = 0x00;
  data[1] = 0x00;

  if (mfile_close(mf)) {
    fprintf(stderr, "ERROR> %s\n", mfile_error(mf));
    return 1;
  }

  return 0;
}
