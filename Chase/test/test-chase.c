// sample compilation:
// gcc -std=gnu11 -g -O3 -falign-loops=64 -Wall cm2.c chase.c 
// gcc -std=gnu11 -fsanitize=address,leak,undefined -fno-omit-frame-pointer -g -O3 -falign-loops=64 -Wall cm2.c chase.c 

#include <stdio.h>
#include <stdlib.h>
#include <assert.h>

#include "xorspp.h"
#include "chase.h"

// macro versions:
#define MIN_CPP(A,B)  (((A)<(B))?(A):(B))
#define MAX_CPP(A,B)  (((A)>(B))?(A):(B))

#if 0
// Helper function to print arrays (for debugging)
static void
print_array(const int *array, int size) {
    for (int i = 0; i < size; ++i) {
        printf("%d ", array[i]);
    }
    printf("\n");
}
#endif

static void
test_chase_new_and_free (int n, int k)
{
  chase_t *ch = chase_new(n, k, 0);
  assert(ch != NULL);

  const int *array = chase_get_array(ch);
  for (int i = 0; i < k; ++i) {
    assert(array[i] == i);
  }

  // Cleanup
  chase_free(ch);
}

static void
test_chase_next(int n, int k)
{
  chase_t *ch = chase_new(n, k, 0);
  assert(ch != NULL);

  int64_t tot = chase_bico(n, k);
  assert(tot > 0);

  // just check that pairs are always 1- or 2-apart
  for (int64_t i = 0; i < tot-1 && i < 10000; ++i) {
    chase_pair_t pair = chase_next(ch);
    int d = abs(pair.rem - pair.add);
    assert(1 == d || 2 == d);
  }

  // Cleanup
  chase_free(ch);
}

static void
test_chase_rank_and_unrank(int n, int k, xors_t *rd)
{
  chase_t *ch = chase_new(n, k, 0);
  assert(ch != NULL);

  // Default initial subset has rank 0
  int64_t rank = chase_rank(ch);
  assert(rank == 0);

  int64_t tot = chase_bico(n, k);
  assert(tot > 0);

  int64_t index = 0;
  if (tot > 1) {
    index = xorspp(rd) % (tot-1);
  }
  // Unrank to a specific index
  chase_unrank(ch, index);
  rank = chase_rank(ch);
  assert(rank == index);

  // Cleanup
  chase_free(ch);
}

static void
test_chase_unrank_next_rank(int n, int k, xors_t *rd)
{
  chase_t *ch = chase_new(n, k, 0);
  assert(ch != NULL);

  // Default initial subset has rank 0
  int64_t rank = chase_rank(ch);
  assert(rank == 0);

  int64_t tot = chase_bico(n, k);
  assert(tot > 0);

  int64_t index = 0;
  int64_t steps = 100000;
  
  int dibit = (xorspp(rd) >> 62) & 0x3;
  switch(dibit) {
    case 0:
      index = 0;
      break;
    case 1:
    case 2:
      index = xorspp2(rd) % tot;
      break;
    case 3:
      index = (tot-steps) > 0 ? (tot-steps) : (tot/2);
      break;
  }

  steps = MIN_CPP(steps, tot-1 - index);
  steps = MAX_CPP(steps, 0);
  //printf("n %4d  k %4d  index %20ld  steps %8ld\n", n, k, index, steps);
  
  // Unrank to a specific index
  chase_unrank(ch, index);
  for (int64_t i = 0; i < steps; ++i) {
    chase_next(ch);
  }
  rank = chase_rank(ch);
  assert(rank == (steps+index));

  // Cleanup
  chase_free(ch);
}

static void
test_chase_bico(void)
{
  // Example binomial coefficients
  assert(chase_bico(5, 3) == 10);
  assert(chase_bico(5, 5) == 1);
  // maple:  evalf(log[2](binomial(67,30)));  63.11514572
  assert(7886597962249166160 == chase_bico(67, 29));
  assert(0 == chase_bico(67, 30));  // too big
}

int main() {
  // Run all tests
  assert(NULL == chase_new(1000, 100, 0));  // too big

  xors_t rd = xors_init_system(NULL);

  for (int rpt = 0; rpt < 100; ++rpt) {
#define NTEST 8
    int cases[NTEST][2] =
      {{5,3}, {34,6}, {34,7}, {35,6}, {35,7}, {64,31}, {64,32}, {64,33}};

    for (int i = 0; i < NTEST; ++i) {
      int n = cases[i][0], k = cases[i][1];
      test_chase_new_and_free(n, k);
      test_chase_next(n, k);
      test_chase_rank_and_unrank(n, k, &rd);
      test_chase_unrank_next_rank(n, k, &rd);
    }
  }
  test_chase_bico();
  
  printf("All tests passed.\n");

  return 0;
}
