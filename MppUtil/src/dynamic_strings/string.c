#include <ctype.h>
#include "dynamic_strings/string.h"

#ifndef MAX
#  define MAX(x,y) (((x)>(y))?(x):(y))
#endif

/**
 * Internal mpp_string implementation (with safe type aliasing with the
 * public mpp_string structure).
 */
typedef struct _mpp_string_impl {
  mpp_string str;   ///< Publicly-accessible fields.
  size_t allocated; ///< Size of allocated memory backing the string.
} mpp_string_impl;

#define MIN_ALLOCATION 16
#define MIN_GROW 32

static void mpp_string_ensure_size(mpp_string *mstr, size_t new_len);

void mpp_string_append(mpp_string *mstr, const char *app) {
  if (app == NULL) {
    app = "(nil)";
  }

  size_t app_len = strlen(app);
  size_t new_len = mstr->len + app_len;

  mpp_string_ensure_size(mstr, new_len);
  memmove(&mstr->str[mstr->len], app, app_len);
  mstr->str[new_len] = '\0';
  mstr->len = new_len;
}

void mpp_string_append_c(mpp_string *mstr, char ch) {
  size_t new_len = mstr->len + 1;

  mpp_string_ensure_size(mstr, new_len);
  mstr->str[new_len - 1] = ch;
  mstr->str[new_len] = '\0';
  mstr->len = new_len;
}

void mpp_string_append_n(mpp_string *mstr, const char *app, size_t n) {
  if (app == NULL) {
    app = "(nil)";
  }

  // figure out how many bytes to append
  size_t app_len = 0;
  while (app_len < n && app[app_len] != '\0') {
    app_len++;
  }
  size_t new_len = mstr->len + app_len;

  mpp_string_ensure_size(mstr, new_len);
  memmove(&mstr->str[mstr->len], app, app_len);
  mstr->str[new_len] = '\0';
  mstr->len = new_len;
}

void mpp_string_append_printf(mpp_string *mstr, const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  mpp_string_append_vprintf(mstr, fmt, args);
  va_end(args);
}

void mpp_string_append_vprintf(mpp_string *mstr, const char *fmt, va_list args) {
  // figure out how much space we need
  char tmp;
  va_list args2;
  va_copy(args2, args);
  int needed = vsnprintf(&tmp, 1, fmt, args2);
  va_end(args2);

  if (needed < 0) {
    perror("vsnprintf()");
    mpp_exit( 1 );  //abort();
  }

  size_t app_len = (size_t)needed;
  size_t new_len = mstr->len + app_len;

  mpp_string_ensure_size(mstr, new_len);
  vsnprintf(&mstr->str[mstr->len], app_len + 1, fmt, args);
  mstr->len = new_len;
}

void mpp_string_assign(mpp_string *mstr, const char *new_value) {
  size_t new_len = strlen(new_value);

  mpp_string_ensure_size(mstr, new_len);
  memmove(mstr->str, new_value, new_len);
  mstr->str[new_len] = '\0';
  mstr->len = new_len;
}

mpp_string *mpp_string_new(const char *src) {
  mpp_string_impl *impl = xmalloc(sizeof(*impl));
  mpp_string *str = (mpp_string *)impl;
  size_t len = strlen(src);
  size_t alloc = MAX(MIN_ALLOCATION, len + 1);

  str->len = len;
  str->str = xmalloc(alloc);
  impl->allocated = alloc;
  memcpy(str->str, src, len);
  str->str[len] = '\0';

  return str;
}

char *mpp_string_free(mpp_string *mstr, bool free_str) {
  char *ret = mstr->str;
  if (free_str) {
    free(mstr->str);
    ret = NULL;
  }
  free(mstr);
  return ret;
}

void mpp_string_ensure_size(mpp_string *mstr, size_t new_len) {
  mpp_string_impl *impl = (mpp_string_impl *)mstr;
  if (new_len + 1 > impl->allocated) {
    new_len = MAX(new_len, impl->allocated + MIN_GROW);
    mstr->str = xrealloc(mstr->str, new_len + 1);
    impl->allocated = new_len + 1;
  }
}

bool mpp_string_getline(mpp_string *mstr, FILE *fh) {
  const int grow_amount = 2;
  mpp_string_impl *impl = (mpp_string_impl *)mstr;
  char *pos = mstr->str;
  int space = (int)impl->allocated;
  mstr->len = 0;

  while (1) {
    if (fgets(pos, (int)space, fh) == NULL) {
      return false;
    }
    size_t len = strlen(pos);

    if (len == 0) {
      continue;
    }

    mstr->len += len;

    if (pos[len - 1] == '\n') {
      return true;
    }

    mpp_string_ensure_size(mstr, impl->allocated + grow_amount);
    pos = &mstr->str[mstr->len];
    space = (space - len) + grow_amount;
  }
}

void mpp_string_prepend(mpp_string *mstr, const char *pre) {
  if (pre == NULL) {
    pre = "(nil)";
  }

  size_t pre_len = strlen(pre);
  size_t new_len = mstr->len + pre_len;

  mpp_string_ensure_size(mstr, new_len);
  memmove(&mstr->str[pre_len], &mstr->str[0], mstr->len);
  memcpy(&mstr->str[0], pre, pre_len);
  mstr->str[new_len] = '\0';
  mstr->len = new_len;
}

void mpp_string_strip(mpp_string *mstr) {
  // first remove trailing whitespace 
  size_t len = mstr->len;
  size_t white;
  char *s = mstr->str;

  while (len > 0 && isspace(s[len-1])) {
    s[--len] = '\0';
  }

  // now remove leading whitespace 
  for (white = 0; isspace(s[white]); white++) /* do nothing */;

  if (white > 0) {
    len -= white;
    memmove(s, &s[white], len);
  }

  mstr->len = len;
  mstr->str[len] = '\0';
}
