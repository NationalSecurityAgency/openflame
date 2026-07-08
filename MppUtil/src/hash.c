#include "mpp_utilV4.h"
#include "mpp_utilV4_private.h"

// According to the paper (2012), this runs in 2-5 cycles per byte for >= 64 byte inputs.
// At 8 bytes it's 10-20 cycles per byte.
// 
// Oct 2015 on Xeon E5-1620 @ 3.6 GHz -> 69 nsec per 64 byte input

static const uint64_t mpp_siphash_key[2] = {
#if   TEST_ME  // test vectors
  UINT64_C(0x0706050403020100), UINT64_C(0x0f0e0d0c0b0a0908)
#else          // ours
  UINT64_C(0x81591f35e8ac38e9), UINT64_C(0x34d523417884b34f)
#endif
};

#define cROUNDS 2
#define dROUNDS 4

#define ROTL(x, b) (((uint64_t)(x) << (b)) | ((uint64_t)(x) >> (64 - (b))))

#define U8TO64_LE(p)                                         \
  ((((uint64_t)(p)[0])      ) | (((uint64_t)(p)[1]) <<  8) | \
   (((uint64_t)(p)[2]) << 16) | (((uint64_t)(p)[3]) << 24) | \
   (((uint64_t)(p)[4]) << 32) | (((uint64_t)(p)[5]) << 40) | \
   (((uint64_t)(p)[6]) << 48) | (((uint64_t)(p)[7]) << 56))

#define SIPROUND                                             \
  do {                                                       \
    v0 += v1;                                                \
    v1 = ROTL(v1, 13);                                       \
    v1 ^= v0;                                                \
    v0 = ROTL(v0, 32);                                       \
    v2 += v3;                                                \
    v3 = ROTL(v3, 16);                                       \
    v3 ^= v2;                                                \
    v0 += v3;                                                \
    v3 = ROTL(v3, 21);                                       \
    v3 ^= v0;                                                \
    v2 += v1;                                                \
    v1 = ROTL(v1, 17);                                       \
    v1 ^= v2;                                                \
    v2 = ROTL(v2, 32);                                       \
  } while(0)

uint64_t mpp_siphash (const uint8_t *object, size_t length, const uint64_t k[2])
{
  uint64_t v0 = k[0] ^ UINT64_C(0x736f6d6570736575);
  uint64_t v1 = k[1] ^ UINT64_C(0x646f72616e646f6d);
  uint64_t v2 = k[0] ^ UINT64_C(0x6c7967656e657261);
  uint64_t v3 = k[1] ^ UINT64_C(0x7465646279746573);

  uint64_t b  = ((uint64_t) length) << 56;

  size_t blocks = length & ~UINT64_C(7);
  size_t i;

  for (i = 0; i < blocks; i += 8) {
    uint64_t m = U8TO64_LE(object + i);
    v3 ^= m;

    for (int j = 0; j < cROUNDS; ++j)
      SIPROUND;

    v0 ^= m;
  }

  switch (length - blocks) {
  case 7: b |= ((uint64_t)object[i + 6]) << 48;
  case 6: b |= ((uint64_t)object[i + 5]) << 40;
  case 5: b |= ((uint64_t)object[i + 4]) << 32;
  case 4: b |= ((uint64_t)object[i + 3]) << 24;
  case 3: b |= ((uint64_t)object[i + 2]) << 16;
  case 2: b |= ((uint64_t)object[i + 1]) <<  8;
  case 1: b |= ((uint64_t)object[i + 0])      ;
  case 0: break;
  }

  v3 ^= b;

  for (int j = 0; j < cROUNDS; ++j) {
    SIPROUND;
  }

  v0 ^= b;
  v2 ^= 0xff;

  for (int j = 0; j < dROUNDS; ++j) {
    SIPROUND;
  }

  return v0 ^ v1 ^ v2 ^ v3;
}

uint64_t mpp_hash_bytes (const void* object, size_t length)
{
  return mpp_siphash(object, length, mpp_siphash_key);
}

uint64_t mpp_hash_string (const char* str)
{
  return mpp_siphash((uint8_t *)str, strlen(str), mpp_siphash_key); 
}

uint64_t mpp_vhash_format (const char *format, va_list vargs)
{
  va_list vargs_copy;

  uint64_t hash_result = 0;
  size_t   print_len   = 0;
  size_t   buff_len    = 0;

  // need a copy for this vsnprintf() call
  va_copy(vargs_copy, vargs);
  long ret = vsnprintf(NULL, 0, format, vargs_copy);
  va_end(vargs_copy);
  if (ret < 0) {
    // TODO: should we warn??
    goto DONE;
  }
  print_len = 1 + ret;
  
  // small guys use stack
  if (print_len <= MPRINT_MALLOC_THRESH) {
    buff_len = print_len;
    char buff[buff_len];

    print_len = vsnprintf(buff, buff_len, format, vargs);
    //printf("XX PE %4ld  %ld - %s\n", MY_PROC, print_len, buff);

    hash_result = mpp_siphash((uint8_t *)buff, print_len, mpp_siphash_key);
  }
  // else malloc + free
  else {
    // next power-of-2 size (help on fragmentation)
    buff_len = 1uL << mpp_ceil_log2(print_len);
    
    char *buff = malloc(buff_len * sizeof(*buff));
    if (NULL == buff) {
      printf("ERROR: malloc failed in %s (print_len %zd  buff_len %zd)\n",
              __func__, print_len, buff_len);
      mpp_exit(1);
    }
    print_len = vsnprintf(buff, buff_len, format, vargs);
    //printf("YY PE %4ld  %ld %ld - %s\n", MY_PROC, print_len, buff_len, buff);

    hash_result = mpp_siphash((uint8_t *)buff, print_len, mpp_siphash_key);
    free(buff);
    buff = NULL;
  }

 DONE:

  return hash_result;
}

uint64_t mpp_hash_format (const char* format, ...)
{
  va_list vargs;
  va_start(vargs, format);

  uint64_t hash_result = mpp_vhash_format(format, vargs);

  va_end(vargs);

  return hash_result;
}

#if TEST_ME 

#define TOT 64

int main (int argc, char *argv[]) 

{
  long i;
  uint8_t in[TOT];

  for (i = 0; i < TOT; i++) {
    in[i] = i;
    printf("%2ld  %016lx\n", i, mpp_hash_bytes(in, i));
  }

  const int count = 1.0e7;
  printf("performing %d hashes on %d bytes\n", count, TOT);
  for (i = 0; i < count-1; i++) {
    in[0]  = i & 0xff;
    in[0] ^= mpp_hash_bytes(in, TOT) & 0xff;
  }
  printf("complete    - %016lx\n", mpp_hash_bytes(in, TOT));

  printf("test of hash of NULL item\n");
  printf("out: %016lx\n", mpp_hash_bytes(NULL, 0));

  return 0;
}

/* gcc -I. -DTEST_ME=1 -Dmpp_exit=exit -Wall -std=gnu99 -O2 -g hash.c && a.out
    0  726fdb47dd0e0e31
    1  74f839c593dc67fd
    2  0d6c8009d9a94f5a
    3  85676696d7fb7e2d
    4  cf2794e0277187b7
    5  18765564cd99a68d
    6  cbc9466e58fee3ce
    7  ab0200f58b01d137
    8  93f5f5799a932462
    9  9e0082df0ba9e4b0
   10  7a5dbbc594ddb9f3
   11  f4b32f46226bada7
   12  751e8fbc860ee5fb
   13  14ea5627c0843d90
   14  f723ca908e7af2ee
   15  a129ca6149be45e5
   16  3f2acc7f57c29bdb
   17  699ae9f52cbe4794
   18  4bc1b3f0968dd39c
   19  bb6dc91da77961bd
   20  bed65cf21aa2ee98
   21  d0f2cbb02e3b67c7
   22  93536795e3a33e88
   23  a80c038ccd5ccec8
   24  b8ad50c6f649af94
   25  bce192de8a85b8ea
   26  17d835b85bbb15f3
   27  2f2e6163076bcfad
   28  de4daaaca71dc9a5
   29  a6a2506687956571
   30  ad87a3535c49ef28
   31  32d892fad841c342
   32  7127512f72f27cce
   33  a7f32346f95978e3
   34  12e0b01abb051238
   35  15e034d40fa197ae
   36  314dffbe0815a3b4
   37  027990f029623981
   38  cadcd4e59ef40c4d
   39  9abfd8766a33735c
   40  0e3ea96b5304a7d0
   41  ad0c42d6fc585992
   42  187306c89bc215a9
   43  d4a60abcf3792b95
   44  f935451de4f21df2
   45  a9538f0419755787
   46  db9acddff56ca510
   47  d06c98cd5c0975eb
   48  e612a3cb9ecba951
   49  c766e62cfcadaf96
   50  ee64435a9752fe72
   51  a192d576b245165a
   52  0a8787bf8ecb74b2
   53  81b3e73d20b49b6f
   54  7fa8220ba3b2ecea
   55  245731c13ca42499
   56  b78dbfaf3a8d83bd
   57  ea1ad565322a1a0b
   58  60e61c23a3795013
   59  6606d7e446282b93
   60  6ca4ecb15c5f91e1
   61  9f626da15c9625f3
   62  e51b38608ef25f57
   63  958a324ceb064572
*/

#endif
