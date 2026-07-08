/**
 * @file
 * @brief Implementation of dynamic strings.
 *
 * The functions in this header implement simple strings
 * that grow as necessary. There are also some handy utility functions
 * that make things that are normally painful to do properly in C
 * somewhat eaiser (e.g., mpp_string_getline()).
 */
#ifndef DYNAMIC_STRING_H
#define DYNAMIC_STRING_H

#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// slight hack for mpp4; we replace abort() from applications with mpp_exit()
void  mpp_exit(int status);

/**
 * Public data structure for strings. Implementation may use some
 * hidden fields.
 */
typedef struct _mpp_string {
  char *str;  ///< nul-terminated string.
  size_t len; ///< Equivalent to strlen(str).
} mpp_string;

/**
 * Create a new string with an initial value.
 *
 * @param str Initial value of the mpp_string.
 * @warning @a str must not be NULL (but may be an empty string).
 */
mpp_string *mpp_string_new(const char *str);

/**
 * Assign a new value string value.
 *
 * @param mstr mpp_string we're modifying.
 * @param new_value The new value of @a mstr->str.
 * @warning new_value must not be NULL.
 */
void mpp_string_assign(mpp_string *mstr, const char *new_value);

/**
 * Prepend a string at the beginning of an existing mpp_string.
 *
 * @param mstr mpp_string we're modifying.
 * @param pre String to prepend.
 * @warning @a pre must not point to a substring of mstr.
 */
void mpp_string_prepend(mpp_string *mstr, const char *pre);

/**
 * Append a string onto the end of an existing mpp_string.
 *
 * @param mstr mpp_string we're modifying.
 * @param app String to append.
 */
void mpp_string_append(mpp_string *mstr, const char *app);

/**
 * Append a string onto the end of an existing mpp_string, stopping after
 * at most @a n bytes or the first nul byte, whichever comes first.
 */
void mpp_string_append_n(mpp_string *mstr, const char *app, size_t n);

/**
 * Append a single character onto the end of an existing mpp_string.
 *
 * @param mstr mpp_string we're modifying.
 * @param ch Character to append.
 */
void mpp_string_append_c(mpp_string *mstr, char ch);

/**
 * Set the new value of a mpp_string to a string created with a
 * printf()-style format string.
 *
 * @param mstr mpp_string we're modifying.
 * @param fmt A printf()-style format string.
 * @param ... The arguments to @a fmt.
 */
void mpp_string_append_printf(mpp_string *mstr, const char *fmt, ...)
#ifdef __GNUC__
  __attribute__ ((format (printf, 2, 3)))
#endif
  ;

/**
 * The "v" version of mpp_string_append_printf().
 *
 * @param mstr mpp_string we're modifying.
 * @param fmt A printf()-style format string.
 * @param args The arguments to @a fmt.
 */
void mpp_string_append_vprintf(mpp_string *mstr, const char *fmt, va_list args)
#ifdef __GNUC__
  __attribute__ ((format (printf, 2, 0)))
#endif
  ;

/**
 * Remove all leading and trailing whitespace from a string.
 *
 * @param mstr mpp_string we're modifying.
 */
void mpp_string_strip(mpp_string *mstr);

/**
 * Free the memory associated with a string. Optionally, one may choose
 * to free the #mpp_string without freeing the underlying character data
 * associated with it; e.g., to build up a string dynamically and then
 * use it with functions that don't know anything about #mpp_string's.
 * For example:
 *
 * @code
 * char *s;
 * mpp_string *string = mpp_string_new("hello");
 * mpp_string_append(string, " world");
 * s = mpp_string_free(string, false);
 * // ... do something with s
 * free(s);
 * @endcode
 *
 * @param mstr The string to free.
 * @param free_str If true, also frees @a mstr->str. If false, the
 *                 caller is responsible for calling @c free on
 *                 @a mstr->str (which will also be returned for convenience).
 * @return NULL if @a free_str is true, or @a mstr->str if @a free_str is false.
 */
char *mpp_string_free(mpp_string *mstr, bool free_str);

/**
 * Safely and properly get a single line from a file handle. Calls
 * fgets() and ensures that a full line is read into @a mstr.
 *
 * @param mstr The mpp_string to store the line.
 * @param fh The file handle.
 * @return true on success, false on error or EOF (caller must use feof() and
 * ferror() on @a fh to determine which occurred).
 */
bool mpp_string_getline(mpp_string *mstr, FILE *fh);

/**
 * @c NULL-checking version of @c malloc. Aborts the program if memory
 * allocation fails.
 *
 * @param size bytes to allocate
 */
static inline void *xmalloc(size_t size) {
  void *p = malloc(size);
  if (p == NULL) {
    perror("malloc()");
    mpp_exit( 1 );  //abort();
  }
  return p;
}

/**
 * @c NULL-checking version of @c calloc. Aborts the program if memory
 * allocation fails.
 *
 * @param nmemb number of elements to allocate and zeroize
 * @param size size in bytes of each element
 */
static inline void *xcalloc(size_t nmemb, size_t size) {
  void *p = calloc(nmemb, size);
  if (p == NULL) {
    perror("calloc()");
    mpp_exit( 1 );  //abort();
  }
  return p;
}

/**
 * @c NULL-checking version of @c realloc. Aborts the program if memory
 * reallocation fails. Arguments are passed directly to @c realloc, so
 * @c xrealloc has the same behavior (e.g., if @a ptr is @c NULL or @a size
 * is 0).
 *
 * @param ptr the original pointer
 * @param size the new size in bytes
 * @warning This function may be unavailable on some platforms (if the
 *          platform does not supply realloc()). 
 */
static inline void *xrealloc(void *ptr, size_t size) {
  void *newp = realloc(ptr, size);
  if (newp == NULL) {
    perror("realloc()");
    mpp_exit( 1 );  //abort();
  }
  return newp;
}

#endif
