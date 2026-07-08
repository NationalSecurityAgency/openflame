#include <dynamic_strings/int_list.h>

struct _mpp_int_list {
  char *str;          // copy of string
  int64_t count;      // number of items in list
  int64_t index;      // index of current location
                      // everything below is relative to index:
  char *str_next;     // pointer to next piece to parse
  int64_t start;      // start of current interval
  int64_t increment;  // increment for current interval
  int64_t end;        // end for current interval - [start, end] by increment
};

mpp_int_list *mpp_int_list_create(char *string, int64_t (*parse_special)(char *, char**))

{
  mpp_int_list *t=NULL;
  bool failed=false;

  if (NULL != parse_special) {
    printf( "parse_special not yet implemented!!!\n" );
    exit( 1 );
  }

  if (NULL == string) {
    failed = true;
    goto DONE;
  }
  t = malloc( sizeof( mpp_int_list ) );
  if (NULL == t) {
    failed = true;
    goto DONE;
  }
  // set the whole thing to '0' (important for t->str)
  memset( t, 0, sizeof( mpp_int_list ) );

  // dupe the string
  t->str = strdup( string );
  if (NULL == t->str) {
    failed= true;
    goto DONE;
  }

  // set total to unknown and call reset (which will compute it)
  t->count = -1;
  if (mpp_int_list_reset( t ) < 0) {
    failed = true;
    goto DONE;
  }

 DONE:
  if (failed) {
    mpp_int_list_destroy( t );
    t = NULL;
  }

  return t;
}

int     mpp_int_list_destroy(mpp_int_list *t)

{
  if (NULL == t)
    // nothing to do
    return -1;
  if (NULL != t->str) {
    free( t->str );
    t->str = NULL;
  }
  free( t );
  return 0;
}

int     mpp_int_list_reset(mpp_int_list *t)

{
 RESET:
  // reset t->index and dependent items
  t->index     = 0;
  t->str_next  = t->str;
  t->start     = 0;
  t->increment = 1;
  t->end       = -1;

  // if count >= 0, then we already know how many items there are and are done
  if (t->count >= 0)
    return 0;

  // else we need to parse it to determine this value
  int64_t count=0;

  while (1) {
    // it's safe to call _next without knowing the total count
    if (mpp_int_list_next( t ) >= 0)  count++;
    else                              break;
  }
  // set total and reset again (it will terminate this time)
  t->count = count;
  goto RESET;
}

int64_t mpp_int_list_count(mpp_int_list *t)

{
  return t->count;
}

// this function assumes no knowledge of total count
// it returns the next non-negative integer, or
// -1 if done, < -1 on error

int64_t mpp_int_list_next(mpp_int_list *t)

{
  int64_t ret;
  char delim[] = ", \f\n\r\t\v";  // comma and whitespace

  // continue on current interval if possible...
  if (t->start <= t->end) {
    ret = t->start;
    t->start += t->increment;  // update to next value to return
    t->index += 1;             // update index (book-keeping)
    return ret;
  }

  // ... else reset current interval and parse string
  t->start     = 0;
  t->increment = 1;
  t->end       = -1;

  char *ptr = t->str_next;
  while (*ptr != '\0') {
    int c = *ptr;
    int n;
    int64_t s, e, i;

    // we need to skip whitespace and commas
    if (NULL != strchr( delim, c )) {
      //printf(" hi1 - %d ('%c')\n", c, c );
      ptr++;
      continue;
    }

    // look for "a-b/c"
    if      (3 == sscanf( ptr, "%ld-%ld/%ld%n", &s, &e, &i, &n)) {
      if (i < 1) {
        printf( "increment (%ld) must be positive\n", i );
        return -2;
      }
    }
    // look for "a-b:c"
    else if (3 == sscanf( ptr, "%ld-%ld:%ld%n", &s, &e, &i, &n)) {
      if (i < 1) {
        printf( "increment (%ld) must be positive\n", i );
        return -2;
      }
    }
    // look for "a-b"
    else if (2 == sscanf( ptr, "%ld-%ld%n", &s, &e, &n)) {
      i = 1;
    }
    // look for "a"
    else if (1 == sscanf( ptr, "%ld%n", &s, &n)) {
      e = s;
      i = 1;
    }
    else if (0) {
      // TODO: add parse_special feature
    }
    else {
      printf( "parsing failed @ %s\n", ptr );
      return -3;
    }

    // first update location in string
    ptr += n;
    t->str_next = ptr;
    
    // we have an interval specified by [s,e:i]
    t->start     = s;
    t->end       = e;
    t->increment = i;

    // update it once
    ret = t->start;
    t->start += t->increment;  // update to next value to return
    t->index += 1;             // update index (book-keeping)
    return ret;
  }

  return -1;  // nothing found
}

int64_t mpp_int_list_ith(mpp_int_list *t, int64_t index)

{
  int64_t ret=-10;

  if (index < 0)
    return -11;  // bogus

  // reset if needed
  if (t->index > index) {
    ret = mpp_int_list_reset( t );
    if (ret)
      return -12;
  }

  while (t->index <= index) {
    if (t->index == index)
      // this is ours:
      return mpp_int_list_next( t );
    // keep trying
    ret = mpp_int_list_next( t );
    if (ret < 0)
      return ret;  // failed
  }

  // logical error!
  return -13;
}

