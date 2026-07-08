#include <stdbool.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifndef INT_LIST_H
#define INT_LIST_H

// incomplete type
typedef struct _mpp_int_list mpp_int_list;

/* allowed strings have components of the form:
     a
     a-b
     a-b/c
     a-b:c
   a and b must be non-negative and define the interval
   c is the increment; it must be positive

   the components are delimited by commas or whitespace
   
   parse_special is intended to let the user handle special tokens
   which don't parse as above (e.g. "ZERO", "NULL", etc.)
   currently it is unimplemented
*/

mpp_int_list *mpp_int_list_create(char *string, int64_t (*parse_special)(char *, char**));
int     mpp_int_list_destroy(mpp_int_list *i);
int     mpp_int_list_reset(mpp_int_list *i);
int64_t mpp_int_list_count(mpp_int_list *i);
int64_t mpp_int_list_next(mpp_int_list *i);
int64_t mpp_int_list_ith(mpp_int_list *i, int64_t index);

#endif  // End: ndef INT_LIST_H


