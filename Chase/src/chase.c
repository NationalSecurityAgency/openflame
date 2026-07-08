#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "bitops.h"
#include "chase.h"

// we decided we always want robust MIN,MAX
#undef MIN
#undef MAX

// MAX, MIN without multiple evaluations of arguments:
#if defined(__GNUC__) || defined(__clang__)
#  define MIN(a,b)                              \
  ({ typeof (a) _a = (a); typeof (b) _b = (b);  \
    (_a < _b) ? _a : _b; })
#  define MAX(a,b)                              \
  ({ typeof (a) _a = (a); typeof (b) _b = (b);  \
    (_a > _b) ? _a : _b; })
#endif

// macro versions:
#define MIN_CPP(A,B)  (((A)<(B))?(A):(B))
#define MAX_CPP(A,B)  (((A)>(B))?(A):(B))

int64_t
chase_bico (int64_t n, int64_t k)
{
  int64_t g, h, i, l, m, negate;
  uint64_t ans;
  const int64_t nmax   [33] = {0, /* pad by 0 to get F90-like arrays (1-up) */
    9223372036854775807L, 4294967296L, 3810779L, 121977L, 16175L, 4337L,
    1733L, 887L, 534L, 361L, 265L, 206L, 169L, 143L, 125L, 111L, 101L, 94L,
    88L, 83L, 79L, 76L, 74L, 72L, 70L, 69L, 68L, 67L, 67L, 66L, 66L, 66L};
  const int64_t safemax[33] = {0, /* pad by 0 to get F90-like arrays (1-up) */
    9223372036854775807L, 3037000500L, 2642246L, 86251L, 11724L, 3218L,
    1313L, 684L, 419L, 287L, 214L, 169L, 139L, 119L, 105L, 95L, 87L, 81L,
    76L, 73L, 70L, 68L, 66L, 64L, 63L, 62L, 62L, 61L, 61L, 61L, 61L, 61L};

  if (k == 0)  return 1;
  if (k <  0)  return 0;
  negate = 0;
  if (k >= n) {
    if (k == n)  return 1;
    if (n >= 0)  return 0;
    negate = k&1;
    n = k-n-1;
  }

  if ((n-k) < k)  k = n-k;
  // now 0 < n and 0 <= k <= n/2

  ans = 1;
  if (k == 0) {
    ;  // do nothing, ans == 1
  }
  else if ((k <= 32) && (n <= safemax[k])) {
    for (i = 1; i <= k; i++) {
      ans = (ans * (n-i+1)) / i;
    }
  }
  else if ((k <= 32) && (n <= nmax[k])) {
    // Exact result fits in 63 bits but we must take care to avoid overflow.
    // First compute as many terms as we can safely
    for (l = k-1; l >= 1; l--) {
      if (n <= safemax[l])
	break;
    }
    for (i = 1; i <= l; i++) {
      ans = (ans * (n-i+1)) / i;
    }
    // Now do the remaining terms the hard way
    for (i = l+1; i <= k; i++) {
      // Compute g = gcd(n-i+1,i)
      g = n-i+1;
      h = i;
      while (h != 0) {
	m = g % h;
	g = h;
	h = m;
      }
      ans = (ans / (i/g)) * ((n-i+1) / g);
    }
  }
  else {
    // Return 0 for values that are too large
    return 0;
  }
  if (negate)
    ans = -ans;

  return ans;
}

chase_t *
chase_new(int n, int k, uint64_t opt)
{
  chase_t *ch = NULL;

  if (n < 0 || k < 0 || k > n) {
    // bad params
    goto DONE;
  }
  if (0 == chase_bico(n, k)) {
    // measured at ~100 nsec (2025), but depends on n,k
    // out-of-range, other chase functions will fail
    goto DONE;
  }
  
  const int length = 1 + k;  // 1 extra int used internally by library
  // c99 flexible array:
  ch = calloc(1, sizeof(chase_t) + length*sizeof(int));
  if (NULL == ch) {
    goto DONE;
  }

  ch->n   = n;
  ch->k   = k;
  ch->opt = opt;

  chase_unrank(ch, 0);

DONE:
  return ch;
}

void chase_free(chase_t *ch)
{
  free(ch);
}

const int *
chase_get_array(const chase_t *ch)
{
  return ch->c;
}

// gets the corresponding rank/index (0-based) for a combination
int64_t
chase_rank(const chase_t *ch)
{
  int64_t index = 0;

  int k = ch->k;
  int j = 0;

  while (1) {
    do {
      if (0 == k) {
        return index;
      }
      j = ch->c[k-1];
      index += chase_bico(j, k);
      --k;
    } while (0 == (j % 2));
    while (1) {
      if (0 == k) {
        return index;
      }
      --j;
      --k;
      if (ch->c[k] == j) {
        if (1 == (j % 2)) {
          continue;
        }
        else {
          break;
        }
      }
      index += chase_bico(j, k);
      ++k;
    }
  }
}

// given an rank/index in [0, C(n,k)), sets the internal state of ch
void
chase_unrank(chase_t *ch, int64_t index)
{
  if (ch->k <= 0) {
    return;  // degenerate case
  }

  int n = ch->n;
  int k = ch->k;

  --n;
  while (1) {
    if (0 == index) {
      for (int i = 0; i < k; ++i) {
        ch->c[i] = i;
      }
      goto DONE;
    }

    int64_t x;
    do {
      x = chase_bico(n, k);
      --n;
    } while (x > index);
    ch->c[--k] = 1+n;
    index -= x;
    if (1 == (n % 2)) {
      continue;
    }

    while (1) {
      if (0 == k) {
        goto DONE;
      }
      x = chase_bico(n, k-1);
      --n;
      if (x <= index) {
        index -= x;
        continue;
      }
      ch->c[--k] = 1+n;
      if (0 == (n % 2)) {
        continue;
      }
      break;
    }
  }

DONE:
  ch->c[ch->k] = 2*ch->n;
  
  int z = 0;
  while (z == ch->c[z]) {
    ++z;
  }
  ch->z = z;
}

