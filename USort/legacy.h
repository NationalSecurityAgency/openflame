// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Declarations used by the legacy functions like usortx.


/*** USEFUL MACROS ***/

#define SWAP(a,b,c) (c = a, a = b, b = c)


// A crude scheme for figuring out the best radix
#if (defined(__GNUC__) || defined(__INTEL_COMPILER)) && (defined(__x86_64) || defined(__x86_64__))
#define BESTR 5
#define BESTRX 5
#else
#define BESTR 6
#define BESTRX 5
#endif

#define BESTRBIG BESTR


/*** INTERNAL SERIAL FUNCTIONS ***/

// The functions declared here are intended to be private to the usort
// package, but they are made external to enable separate compilation.

// A data structure that expresses a plan for usortx.  The plan will
// only be executed if there is enough scratch space available.
typedef struct plan_s {
  bool  kill;     // are we killing singletons?
  int64_t lgradix;  // bits in the optimum radix
  int64_t phases; // number of sorting phases
  int64_t lb;     // low bit at which to start sorting
  int64_t ub;     // 64 - _leadz(mask)
  int64_t bs;     // block size (pocket size) in words
  int64_t room;   // number of blocks that fit in the original array
  int64_t need;   // words of scratch space needed
} plan_t;

// Function usort_count_field() counts the items x[0:n-1] by the bit
// field lb:lb+r-1, storing the counts in c[0:2^r-1].  Each item
// occupies s bytes.

static void
usort_count_field(void* x, int64 n, size_t s, int64 lb, int64 r, uint64 c[]);

// Function usort_inplace_radix_exchange() performs one pass of in-place
// radix-exchange sorting on bits lb:lb+r-1 of the s-byte items x[0:n-1].
// The array c[0:2^r-1] is an input if 'have_counts' and an output otherwise.
// Assumes that 1 <= r <= MAXRX.

static void
usort_inplace_radix_exchange(void* x, int64 n, size_t s, int64 lb, int64 r, uint64 c[],
                             bool have_counts);

// Function usort_radix_pass() does stable sorting on bits lb:lb+r-1 of
// the s-byte items x[0:n-1], with output packed into the disjoint array
// y[0:n-1], given the counts c[0:2^r-1].

static void
usort_radix_pass(int64 n, void* x, void* y, int64 r, int64 lb, uint64 c[], size_t s);

// Function usort_radix_pass_inner() distributes the s-byte items x[0:n-1]
// on bits lb:lb+r-1 into the pockets pointed to by a[0:n-1].

static void
usort_radix_pass_inner(int64 n, void* x0, void** a, int64 r, int64 lb, size_t s);

// Function usort_make_serial_plan() computes a plan for fast
// out-of-place radix sorting assuming uniform data.  Inputs: n0 =
// minimum number of items, n1 = maximum number of items, s = bytes per
// item, m = mask under which to sort, r = maximum and preferred radix
// size.  The flag plan->kill should also be set properly.  A nonzero
// return means that no plan was found due to holes in the mask, so
// nusort and ipsort must be used instead; the return value is the mask
// to pass to nusort, and then ipsort must be called to finish up.

static uint64
usort_make_serial_plan(int64 n0, int64 n1, size_t s, uint64 m, int64 r, plan_t *plan);

// The function usort_legacy_uniformsort() "does the real usort work".
// It assumes that the scratch space y[] is adequate, allowing for
// cache-alignment.  Input comes from x[], and output is placed in z[],
// which may overlap x[] provided that z <= x.  The return value is the
// mask on which non-uniform sorting must be done within z[]; if the
// uniform sort succeeded, then this mask will be zero.
//
// There is essentially no penalty for sorting out of place (z != x); it
// only affects the final repacking, which is always required unless the
// first pass discovers nonuniformity.

static uint64
usort_legacy_uniformsort(void* x, int64 n, size_t s, uint64 m,
                         void* y, plan_t *plan, void* z);

// The function usort_legacy_nonuniformsort() sorts the s-byte items
// x[0:n-1] under the mask m, using a radix sort with at most r0 bits
// per pass.  The array y[0:n-1] is available as scratch space, and
// the results are placed in z[0:n-1].  Obviously x[] and y[] must be
// disjoint.  We allow z[] to coincide or overlap with either x[] or
// y[], but it must not overlap both.  Parameters have been checked for
// validity: n is positive, m is nonzero, r0 is between 1 and MAXR
// inclusive, y is non-NULL, etc.  Items are not expected to be
// uniformly distributed.  The return value is always zero (!?).
//
// There is no penalty for sorting out of place, but an extra copy
// operation is required if z[] shares space with x[] (resp. y[]) and
// the number of phases is odd (resp. even).

static int64
usort_legacy_nonuniformsort(void* x, int64 n, size_t s, uint64 m,
                            void* y, int64 r0, void* z);

// usort_legacy_killsort() is like usort_legacy_uniformsort(), but
// eliminates as many singletons as it can (items whose key is unique).
// Input is x (n s-byte items), scratch is y (size t > 0), destination
// is z, preferred lg(radix) is r; return value is number of items kept.
// The mask must be contiguous.

static int64
usort_legacy_killsort(void* x, int64 n, size_t s, uint64 m,
                      void* y, size_t t, int64 r, void* z);

// Sort stably from x[] to z[], assuming that no element has to
// move very far.
static void
usort_legacy_nearsort(void* x, int64 n, size_t s, uint64 m, void* z);
