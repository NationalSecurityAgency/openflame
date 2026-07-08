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

  uint8_t *data = mfile_address(mf, sizeof(uint8_t));
  fprintf(stdout, "length : %zu\n", mfile_count(mf));
  fprintf(stdout, "%02x %02x %02x %02x %02x %02x\n", data[0], data[1], data[2], data[3], data[4],
          data[5]);

  data = mfile_slice(mf, sizeof(uint8_t), 1, 4);
  fprintf(stdout, "length : %zu\n", mfile_count(mf));
  fprintf(stdout, "%02x %02x %02x %02x\n", data[0], data[1], data[2], data[3]);

  data = mfile_address(mf, sizeof(uint8_t));
  fprintf(stdout, "length : %zu\n", mfile_count(mf));
  fprintf(stdout, "%02x %02x %02x %02x %02x %02x\n", data[0], data[1], data[2], data[3], data[4],
          data[5]);

  if (mfile_close(mf)) {
    fprintf(stderr, "ERROR> %s\n", mfile_error(mf));
    return 1;
  }

  if (mfile_open(&mf, argv[1], MFILE_READ_ONLY)) {
    fprintf(stderr, "ERROR> %s\n", mfile_error(mf));
    return 1;
  }

  data = mfile_slice(mf, sizeof(uint8_t), 1, 4);
  fprintf(stdout, "length : %zu\n", mfile_count(mf));
  fprintf(stdout, "%02x %02x %02x %02x\n", data[0], data[1], data[2], data[3]);

  data = mfile_address(mf, sizeof(uint8_t));
  fprintf(stdout, "length : %zu\n", mfile_count(mf));
  fprintf(stdout, "%02x %02x %02x %02x %02x %02x\n", data[0], data[1], data[2], data[3], data[4],
          data[5]);

  data = mfile_slice(mf, sizeof(uint8_t), 2, 4);
  fprintf(stdout, "length : %zu\n", mfile_count(mf));
  fprintf(stdout, "%02x %02x %02x %02x\n", data[0], data[1], data[2], data[3]);

  if (mfile_close(mf)) {
    fprintf(stderr, "ERROR> %s\n", mfile_error(mf));
    return 1;
  }

  return 0;
}
