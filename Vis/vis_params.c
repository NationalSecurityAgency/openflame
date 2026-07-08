/**
 * @file vis_params.c
 * @brief Functions for reading and writing parameters
 */

#include "vis_private.h"

/**
 * Return a filename that in pointer than can be passed to free().
 *
 * @param basename  Basename of file with timestamp.
 * @param ext       Extension to add to the filename (using snprintf( ..., "fname.%s", ext )).
 *
 * @return Returns a char* containing the filename (caller should free
 * the pointer).
 */
static char *
getFilenameWithTimeStamp(char *basename, char *ext)
{
  // NOTE: 21 is max len of (".%ld", uint64_t)
  int   extlen    = (NULL == ext) ? 0 : strlen(ext);
  int   total_len = strlen(basename) + 23 + extlen;
  char *fname     = (char *)malloc(total_len);

  if (fname == NULL) {
    fprintf(stderr, "ERROR: Failed to allocate space for fname in %s\n", __func__);
    return NULL;
  }

  struct timeval tp;
  uint64_t       now;

  gettimeofday(&tp, NULL);
  // time, in microseconds
  now = tp.tv_sec * 1000000uL;
  now += tp.tv_usec;

  if (NULL != ext)
    snprintf(fname, total_len, "%s.%ld.%s", basename, now, ext);
  else
    snprintf(fname, total_len, "%s.%ld", basename, now);

  return fname;
}

int64_t
readParameters(char *fname, scene_t *scene)
{
  FILE *fp = fopen(fname, "r");
  if (fp == NULL) {
    fprintf(stderr, "ERROR: Failed to open parameters from file %s\n", fname);
    return FOPEN_FAILED;
  }

  int64_t ret = SUCCESS;

  fseek(fp, 0, SEEK_END);
  int64_t fsize = ftell(fp);
  fseek(fp, 0, SEEK_SET);

  if (fsize != sizeof(scene_t))
    ret = INVALID_PARAMS;
  else if (1 != fread((void *)(scene), sizeof(scene_t), 1, fp))
    ret = FREAD_FAILED;
  else
    fprintf(stderr, "Read parameters from %s\n", fname);

  fclose(fp);

  return ret;
}

void
replaceSlash(char *path, char c)
{
  size_t len = strlen(path);
  for (size_t i = 0; i < len; ++i) {
    if (path[i] == '/') { path[i] = c; }
  }
}

void
replaceLeadingDots(char *path, char c)
{
  size_t len = strlen(path);
  for (size_t i = 0; i < len; ++i) {
    if (path[i] == '.') { path[i] = c; }
    else {
      break;
    }
  }
}

int64_t
writeParameters(char *basename, scene_t *scene)
{
  int64_t retval = SUCCESS;
  if (basename == NULL) basename = "params";

  char *fname = getFilenameWithTimeStamp(basename, "params");
  FILE *fp    = fopen(fname, "w");

  if (fp == NULL) {
    fprintf(stderr, "ERROR: Failed to open parameter file for writing\n");
    retval = FOPEN_FAILED;
    goto DONE;
  }
  if (1 != fwrite((void *)scene, sizeof(scene_t), 1, fp)) {
    fprintf(stderr, "ERROR: Failed to write parameters to file %s\n", fname);
    retval = FWRITE_FAILED;
    goto DONE;
  }
  else
    fprintf(stderr, "Wrote parameters to: \"%s\"\n", fname);

DONE:
  if (NULL != fp) fclose(fp);
  free(fname);
  return retval;
}

void
writeBMPScreenshot(char *basename)
{
  // The bits representing the bitmap pixels are packed in rows. The
  // size of each row is rounded up to a multiple of 4 bytes (a 32-bit
  // DWORD) by padding.

  uint8_t header_data[0x36] = { 0x42, 0x4D, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x36,
                                0x00, 0x00, 0x00, 0x28, 0x00, 0x00, 0x00, 0xB0, 0x04, 0x00, 0x00,
                                0x84, 0x03, 0x00, 0x00, 0x01, 0x00, 0x18, 0x00, 0x00, 0x00, 0x00,
                                0x00, 0x00, 0x99, 0x00, 0x00, 0x12, 0x0B, 0x00, 0x00, 0x12, 0x0B,
                                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };

  size_t header_size = sizeof(header_data);

  printf("%d x %d\n", SCREEN_WIDTH, SCREEN_HEIGHT);
  header_data[0x12]     = (uint8_t)((uint32_t)SCREEN_WIDTH & 0xff);
  header_data[0x12 + 1] = (uint8_t)(((uint32_t)SCREEN_WIDTH & 0xff00) >> 8);
  header_data[0x12 + 2] = (uint8_t)(((uint32_t)SCREEN_WIDTH & 0xff0000) >> 16);
  header_data[0x12 + 3] = (uint8_t)(((uint32_t)SCREEN_WIDTH & 0xff000000) >> 24);
  header_data[0x16]     = (uint8_t)((uint32_t)SCREEN_HEIGHT & 0xff);
  header_data[0x16 + 1] = (uint8_t)(((uint32_t)SCREEN_HEIGHT & 0xff00) >> 8);
  header_data[0x16 + 2] = (uint8_t)(((uint32_t)SCREEN_HEIGHT & 0xff0000) >> 16);
  header_data[0x16 + 3] = (uint8_t)(((uint32_t)SCREEN_HEIGHT & 0xff000000) >> 24);

  uint8_t *data =
      (uint8_t *)malloc(3 * (SCREEN_WIDTH + 4) * SCREEN_HEIGHT);  // Add 4 to width for safety

  if (NULL == data) {
    fprintf(stderr, "ERROR: Failed to allocate space for data in %s\n", __func__);
    return;
  }

  int64_t i, j;
  size_t  index = 0;
  for (j = SCREEN_HEIGHT - 1; j >= 0; --j) {
    for (i = 0; i < SCREEN_WIDTH; ++i) {
      data[index]     = (uint8_t)(point(i, j) & 0xff);
      data[index + 1] = (uint8_t)((point(i, j) & 0xff00) >> 8);
      data[index + 2] = (uint8_t)((point(i, j) & 0xff0000) >> 16);
      index += 3;
    }
    while ((index & 0x3) != 0) {
      index++;
      data[index] = 0;
    }
  }

  uint32_t total_size   = index + header_size;
  header_data[0x2]      = (uint8_t)((uint32_t)total_size & 0xff);
  header_data[0x2 + 1]  = (uint8_t)(((uint32_t)total_size & 0xff00) >> 8);
  header_data[0x2 + 2]  = (uint8_t)(((uint32_t)total_size & 0xff0000) >> 16);
  header_data[0x2 + 3]  = (uint8_t)(((uint32_t)total_size & 0xff000000) >> 24);
  header_data[0x22]     = (uint8_t)((uint32_t)index & 0xff);
  header_data[0x22 + 1] = (uint8_t)(((uint32_t)index & 0xff00) >> 8);
  header_data[0x22 + 2] = (uint8_t)(((uint32_t)index & 0xff0000) >> 16);
  header_data[0x22 + 3] = (uint8_t)(((uint32_t)index & 0xff000000) >> 24);

  if (basename == NULL) basename = "screenshot";

  char *fname = getFilenameWithTimeStamp(basename, "bmp");
  FILE *fp    = fopen(fname, "w");

  if (fp == NULL) {
    fprintf(stderr, "ERROR: Failed to open screenshot file for writing\n");
    goto DONE;
  }
  if (header_size != fwrite((void *)header_data, sizeof(uint8_t), header_size, fp)) {
    fprintf(stderr, "ERROR: Failed to write file header %s\n", fname);
    goto DONE;
  }
  if (index != fwrite((void *)data, sizeof(uint8_t), index, fp)) {
    fprintf(stderr, "ERROR: Failed to write data to file %s\n", fname);
    goto DONE;
  }
  else
    fprintf(stderr, "Wrote screenshot to: \"%s\"\n", fname);

DONE:
  if (NULL != fp) fclose(fp);
  free(fname);
  free(data);
}
