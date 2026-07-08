#ifndef __MFILE_H__
#define __MFILE_H__

/**
 * \mainpage mfile
 *
 * \section purpose Purpose
 *
 * This library provides a lightweight wrapper around the mmap system call.
 * Intended uses are to access binary data and to serialize data structures.
 *
 * See \ref mfile.h for details on the library interface.
 *
 * \warning mfile does not account for the endianess of the machine, so
 * byte ordering of multi-byte elements must be handled by the user code.
 *
 *
 * \section example Example
 *
 * \code
 * mfile_t *mf;
 * if (mfile_open(&mf, path, MFILE_READ_WRITE)) {
 *   fprintf(stderr, "Failed to open %s because %s\n", path, mfile_error(mf));
 *   exit(1);
 * }
 *
 * float *data = mfile_address(mf, sizeof(float));
 * printf("%s has %lu floats\n", path, mfile_count(mf));
 * printf("element [15] is %f\n", data[15]);
 * data[15] = 2024.0f;
 *
 * mfile_close(mf);
 * mf = NULL;
 *
 * mfile_open(&mf, path, MFILE_READ_ONLY);
 *
 * data = mfile_slice(mf, sizeof(float), 15, 1);
 * printf("element [15], accessed via a slice, is now %.1f\n", data[0]);
 * // the value printed should be 2024.0
 *
 * mfile_close(mf);
 * \endcode
 **/

#include <inttypes.h>

// Open and map
#define MFILE_READ_ONLY       0x00   ///< open file read only          -- writes to mapped objects NOT reflected on disk
#define MFILE_READ_WRITE      0x01   ///< open file for read and write -- writes to mapped objects reflected on disk

typedef struct mfile_t mfile_t;

/**
 * open a file
 *
 * \param[out] **mf     pointer to new mfile_t object
 * \param[in] *path     path to file
 * \param[in]  mode     MFILE_READ_WRITE or MFILE_READ_ONLY
 *
 * \return              0 on success, nonzero otherwise
 **/

int mfile_open(mfile_t **mf, const char *path, uint64_t mode);

/**
 * string describing last error
 *
 * \param[in] mf        mfile object
 *
 * \return              C string describing last error
 **/

const char *mfile_error(mfile_t *mf);

/**
 * close file and destroy mfile object
 *
 * \param[in] mf        mfile object
 *
 * \return              0 on success, nonzero otherwise
 *
 * \note On non-zero return, the mfile object mf is still valid
 * and can be used in mfile_error().
 **/

int mfile_close(mfile_t *mf);

/**
 * Compute the number of objects in mf determined by current cast_size,
 * as set by the most recent call to mfile_address or mfile_slice.
 * If neither has been called, return 0.
 *
 * \param[in] mf        mfile object
 *
 * \return              object count
 **/

size_t mfile_count(mfile_t *mf);

/**
 * return the number of bytes in the underlying file
 *
 * \param[in] mf        mfile object
 *
 * \return              number of bytes
 **/

size_t mfile_file_size(mfile_t *mf);

/**
 * interpret underlying file as an array of objects, each of size cast_size
 *
 * \param[in] mf        mfile object
 * \param[in] cast_size bytes per object
 *
 * \return              pointer to array of objects
 **/

void *mfile_address(mfile_t *mf, size_t cast_size);

/**
 * interpret slice of underlying file as an array of objects
 *
 * \param[in] mf        mfile object
 * \param[in] cast_size bytes per object
 * \param[in] offset    number of objects (of size cast_size) to skip
 * \param[in] count     total number of objects to map
 *
 * \return              pointer to array of objects starting at offset or NULL on error
 **/

void *mfile_slice(mfile_t *mf, size_t cast_size, size_t offset, size_t count);

/**
 * changes the size of the underlying file to contain exactly count objects of size cast_size
 *
 * \param[in] mf        mfile object
 * \param[in] cast_size bytes per object
 * \param[in] count     total number of objects requested
 *
 * \return              0 on success, nonzero otherwise
 *
 * \note mfile_truncate() unmaps the file, so all previous addresses returned by
 * mfile_address() or mfile_slice() are invalid.  Must call one of these functions
 * again to obtain a new address.
 **/

int mfile_truncate(mfile_t *mf, size_t cast_size, size_t count);

#endif
