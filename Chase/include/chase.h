#pragma once

#include <stdint.h>
#include <stdlib.h>

typedef struct {
  uint64_t opt;  // future expansion
  int n;         // total set size
  int k;         // subset size
  int z;         // internal book-keeping
  int c[];       // indices of elements in set (flexible array of size 1+k)
                 //   (the extra int is used internally for efficiency)
} chase_t;

typedef struct {
  int rem;  // index of item last removed from subset
  int add;  // index of item last added to subset
} chase_pair_t;

int64_t chase_bico (int64_t n, int64_t k);
chase_t *chase_new(int n, int k, uint64_t opt);
void chase_free(chase_t *ch);
const int *chase_get_array(const chase_t *ch);
int64_t chase_rank(const chase_t *ch);
void chase_unrank(chase_t *ch, int64_t index);

#define IDIM(A,B)  ((((A)-(B)) > 0) ? ((A)-(B)) : 0)

// inline version can be significantly faster
static inline chase_pair_t
#if defined(__GNUC__)
__attribute__ ((unused))
#endif
chase_next (chase_t *ch)
{
  int *c = ch->c;
  const int z = ch->z;
  chase_pair_t pair;

  if (1 == (c[1] % 2)) {
    if (0 == c[0]) {
      if (1 == (c[z] % 2)) {
        if (c[1+z] == (1 + c[z])) {
          //printf("1:\n");
	  int64_t i = 1 - (c[2+z] % 2);
	  int64_t j = 3*i - 1;
	  pair.rem = c[1+z] - i;
	  pair.add = c[z  ] + j;
	  c[1+z] = pair.rem + j;
	  c[z  ] = pair.add - i;
          ch->z += 2*IDIM(z, -1 + pair.add);
	  return pair;
        }
        else {
          //printf("2:\n");
          int64_t j = 1 - (c[1+z] % 2);
	  j = 2*j - 1;
	  pair.rem = c[z];
	  pair.add = pair.rem + j;
	  c[z] = pair.add;
          ch->z += IDIM(z, -1 + pair.add);
	  return pair;
        }
      }
      else {
        //printf("3:\n");
	pair.rem = z - (z % 2) - 1;
	pair.add = z;
	c[z-1] = z;
        ch->z = pair.rem;
        c[pair.rem] = 1 + pair.rem;
	return pair;
      }
    }
    else {
      //printf("4:\n");
      pair.rem = c[0];
      ch->z = 1;
      pair.add = -1 + pair.rem;
      c[0] = pair.add;
      return pair;
    }
  }
  else {
    if (c[1] == (1 + c[0])) {
      //printf("5:\n"); 
      int64_t i = 1 - (c[2] % 2);
      ch->z = 2;
      c[0] += 2*i-1;
      pair.rem = c[1] - i;
      c[1] = 1 + c[0];
      pair.add = i + c[0];
      return pair;
    }
    else {
      //printf("6:\n"); 
      pair.rem = c[0];
      pair.add = 1 + c[0];
      c[0] = pair.add;
      return pair;
    }
  }
  abort();
}

#undef IDIM
