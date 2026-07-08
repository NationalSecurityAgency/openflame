#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define ACTIMER_MODULE_NAME alltoallv
#include <actimer.h>
#include <mpp_utilV4.h>
#include <xorspp.h>

static int
compare_size_t(const void *a, const void *b)
{
  size_t x = *(const int64_t *) a;
  size_t y = *(const int64_t *) b;
  return (x > y) - (x < y);
}

// Returns 0 on success, 1 on checksum failure, negative on MppUtil error
static int
test_alltoallv(const mpp_alltoall_t *a2a, int scale, int64_t mype, int64_t npes,
               size_t scounts[npes], size_t sdispls[npes],
               size_t rcounts[npes], size_t rdispls[npes])
{
  size_t n_send = (scale - 0.75) * (INT16_MAX + 1);
  uint64_t *sendbuf = mpp_alloc(n_send * sizeof(uint64_t));
  if (NULL == sendbuf)
    return 2;
  xors_t rng = xors_init(PROCS, MY_PROC + 1);
  for (size_t j = 0; j < n_send; j++)
    sendbuf[j] = xorspp(&rng);

  sdispls[0] = 0;
  for (int64_t i = 1; i < npes; i++)
    sdispls[i] = xorspp(&rng) % (n_send + 1);
  qsort(sdispls, npes, sizeof(int64_t), &compare_size_t);

  for (int64_t i = 1; i < npes; i++)
    scounts[i - 1] = sdispls[i] - sdispls[i - 1];
  scounts[npes - 1] = n_send - sdispls[npes - 1];

  int rv = mpp_alltoall(a2a, rcounts, scounts, sizeof(size_t));
  if (rv < 0)
    return rv;

  size_t n_recv = 0;
  for (int64_t i = 0; i < npes; i++) {
    rdispls[i] = n_recv;
    n_recv += rcounts[i];
  }

  size_t max_recv = mpp_max_long(n_recv);
  uint64_t *recvbuf = mpp_alloc(max_recv * sizeof(uint64_t));
  memset(recvbuf, 0x55, n_recv * sizeof(uint64_t));

  /* Do the all-to-all and compare checksums. */

  uint64_t sendsum = 0, recvsum = 0;
  for (int64_t i = 0; i < npes; i++) {
    size_t limit = (i + 1 < npes) ? sdispls[i + 1] : n_send;
    for (size_t j = sdispls[i]; j < limit; j++)
      sendsum += (i + 1) * sendbuf[j];
  }

  rv = mpp_alltoallv(a2a, sizeof(uint64_t),
                     recvbuf, rcounts, rdispls,
                     sendbuf, scounts, sdispls);
  if (rv < 0)
    return rv;

  for (size_t j = 0; j < n_recv; j++)
    recvsum += (mype + 1) * recvbuf[j];

  sendsum = mpp_accum_long(sendsum);
  recvsum = mpp_accum_long(recvsum);

  mpp_free(recvbuf);
  mpp_free(sendbuf);

  return (sendsum != recvsum);
}

int main (int argc, char *argv[])
{
  argc = mpp_util_init(argc, argv, mpp_init_null(0));

  mpp_alltoall_t *a2a[2];
  for (int i = 0; i < 2; i++)
    a2a[i] = mpp_alltoall_create(1);
  mpp_alltoall_init(a2a[0], 0, MPP_A2A_PUT | MPP_A2A_PUTNB, 0, 0, 0);
  mpp_alltoall_init(a2a[1], 0, MPP_A2A_GET | MPP_A2A_GETNB, 0, 0, 0);

  const size_t procs = PROCS;
  size_t (*arrays)[procs] = mpp_alloc(4 * procs * sizeof(size_t));
  size_t *scounts = arrays[0];
  size_t *sdispls = arrays[1];
  size_t *rcounts = arrays[2];
  size_t *rdispls = arrays[3];

  bool ok = true;
  for (int scale = 1; scale <= 8; scale++) {
    int rv = test_alltoallv(a2a[scale % 2], scale, MY_PROC, PROCS,
                            scounts, sdispls, rcounts, rdispls);
    ok &= (rv == 0);
    mprint(0, 1, "%s test %d of 8\n", (rv == 0) ? "PASS" : "FAIL", scale);
    if (rv != 0 && rv != 1) {
      mprint(MY_PROC, 0, "ERROR: return value %d\n", rv);
      mpp_exit(EXIT_FAILURE);
    }
  }

  mpp_free(arrays);
  for (int i = 0; i < 2; i++)
    mpp_alltoall_destroy(a2a[i]);
  mpp_util_fin();
  return !ok;
}
