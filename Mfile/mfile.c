#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include "mfile.h"

struct mfile_t
{
  uint8_t  *addr;            // mmap address
  size_t    slice_offset;    // minimum byte mapped
  size_t    slice_length;    // total bytes mapped
  size_t    slice_align;     // bytes to offset addr by

  size_t    cast_size;       // number of bytes per object
  size_t    page_size;       // size in bytes of OS pages

  int       fd;              // file descriptor
  size_t    file_size;       // size of the underlying file
  int32_t   mmap_proto;      // memory protection READ/WRITE
  int32_t   mmap_flags;      // type of mapping

  char      error[256];      // error string
};

static int
save_path_error(mfile_t *mf, const char *func, const char *op, const char *path)
{
  char buf[192];
  strerror_r(errno, buf, sizeof(buf));
  snprintf(mf->error, sizeof(mf->error), "%s: %s of '%s' failed: %s",
           func, op, path, buf);
  return 1;
}

static int
save_error(mfile_t *mf, const char *func, const char *op)
{
  char buf[192];
  strerror_r(errno, buf, sizeof(buf));
  snprintf(mf->error, sizeof(mf->error), "%s: %s failed: %s",
           func, op, buf);
  return 1;
}

static int
save_message(mfile_t *mf, const char *func, const char *reason)
{
  snprintf(mf->error, sizeof(mf->error), "%s failed: %s", func, reason);
  return 1;
}

int mfile_open(mfile_t **_mf, const char *path, uint64_t mode)
{
  mfile_t *mf = (mfile_t *) calloc(1, sizeof(mfile_t));
  *_mf = mf;
  if (mf == NULL)
    return 1;
  mf->addr = NULL;

  // open file, condition on mode
  switch (mode)
    {
    case MFILE_READ_ONLY:
      mf->fd         = open(path, O_RDONLY);
      mf->mmap_flags = MAP_PRIVATE | MAP_NORESERVE;
      mf->mmap_proto = PROT_READ | PROT_WRITE;
      break;
    case MFILE_READ_WRITE:
      mf->fd         = open(path, O_RDWR | O_CREAT, 0644);
      mf->mmap_flags = MAP_SHARED | MAP_NORESERVE;
      mf->mmap_proto = PROT_READ | PROT_WRITE;
      break;
    default:
      return save_message(mf, __func__, "invalid mode argument");
    }

  if (-1 == mf->fd)
    return save_path_error(mf, __func__, "open", path);

  struct stat stat_buf;
  if (-1 == stat(path, &stat_buf))
    return save_path_error(mf, __func__, "stat", path);

  mf->file_size = stat_buf.st_size;
  mf->page_size = sysconf(_SC_PAGESIZE);

  return 0;
}

const char *mfile_error(mfile_t *mf)
{
  return (mf == NULL) ? "mfile object is NULL" : mf->error;
}

int mfile_close(mfile_t *mf)
{
  // if addr is null, then no mmap is active
  if (mf->addr && -1 == munmap(mf->addr, mf->slice_length))
    return save_error(mf, __func__, "unmap");

  if (mf->fd >= 0 && -1 == close(mf->fd))
    return save_error(mf, __func__, "close");

  free(mf);
  return 0;
}

size_t mfile_count(mfile_t *mf)
{
  if (mf->cast_size == 0 || mf->addr == NULL)
    return 0;
  return (mf->slice_length - mf->slice_align) / mf->cast_size;
}

size_t mfile_file_size(mfile_t *mf)
{
  return mf->file_size;
}

void* mfile_address(mfile_t *mf, size_t cast_size)
{
  if (cast_size == 0) {
    save_message(mf, __func__, "cast_size is 0");
    return NULL;
  }
  return mfile_slice(mf, cast_size, 0, mf->file_size / cast_size);
}

void* mfile_slice(mfile_t *mf, size_t cast_size, size_t offset, size_t count)
{
  mf->cast_size = cast_size;

  size_t byte_offset = offset * mf->cast_size;
  size_t byte_length = count * mf->cast_size;
  size_t max         = byte_offset + byte_length;

  if (byte_offset >= mf->file_size) {
    save_message(mf, __func__, "offset > file_size");
    return NULL;
  }

  // Don't try to go past the end of the file
  byte_length = (max > mf->file_size) ? mf->file_size - byte_offset : byte_length;

  if (mf->addr && -1 == munmap(mf->addr, mf->slice_length)) {
    save_error(mf, __func__, "unmap");
    return NULL;
  }

  // mmap
  // byte_offset must be a multiple of the page_size
  mf->slice_align  = byte_offset % mf->page_size;
  mf->slice_offset = byte_offset - mf->slice_align;
  mf->slice_length = byte_length + mf->slice_align;
  mf->cast_size    = cast_size;

  mf->addr = (uint8_t *) mmap(0, mf->slice_length, mf->mmap_proto, mf->mmap_flags,
                              mf->fd, mf->slice_offset);
  if (MAP_FAILED == mf->addr) {
    save_error(mf, __func__, "map");
    mf->addr = NULL;
    return NULL;
  }

  return mf->addr + mf->slice_align;
}

int mfile_truncate(mfile_t *mf, size_t cast_size, size_t count)
{
  mf->cast_size = cast_size;

  if (mf->addr && -1 == munmap(mf->addr, mf->slice_length))
    return save_error(mf, __func__, "unmap");
  mf->addr = NULL;

  mf->file_size = count * mf->cast_size;
  if (-1 == ftruncate(mf->fd, mf->file_size))
    return save_error(mf, __func__, "ftruncate");

  return 0;
}
