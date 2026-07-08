#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "loom.h"

#define MASK16_64  UINT64_C(0x0000ffff0000ffff)
#define MASK08_64  UINT64_C(0x00ff00ff00ff00ff)
#define MASK04_64  UINT64_C(0x0f0f0f0f0f0f0f0f)
#define MASK02_64  UINT64_C(0x3333333333333333)
#define MASK01_64  UINT64_C(0x5555555555555555)

static inline uint64_t uint64_popcnt( uint64_t x)
{
  x = ( x & MASK01_64) + ( (x >> 1) & MASK01_64);
  x = ( x & MASK02_64) + ( (x >> 2) & MASK02_64);
  x = ( x + (x >> 4)) & MASK04_64;
  x =   x +  (x >> 8);
  x =   x +  (x >> 16);
  x =   x +  (x >> 32);

  return x & 0xff;
}

#define _maskl(x) (((x) == 0) ? UINT64_C(0)   : ((~UINT64_C(0)) << (64-(x))))
#define _popcnt(x) uint64_popcnt(x)

static inline int64_t _trailz (uint64_t x)
{
  return _popcnt ((~x) & (x-1));
}

static uint32_t MT[624];
static int Gindex;

void mt_init(int seed)
{
  MT[0]  = seed;
  Gindex = 0;
  int i;
  uint32_t temp;
  for (i = 1; i < 624; i++)
  {
    temp = (1812433253 * (MT[i - 1] ^ (MT[i - 1] >> 30))) + i;
    MT[i] = temp & 0xffffffff;
  }
}

void mt_gen_numbers()
{
  int i;
  int i1 = 1;
  int i397 = 397;
  uint32_t y;
  for (i = 0; i < 624; i++)
  {
    y = (MT[i] & 0x80000000) ^ (MT[i1] & 0x7fffffff);
    MT[i] = MT[i397] ^ (y >> 1);
    if ((y & 1) == 1)
      MT[i] ^= 2567483615u;
    i1++;
    i397++;
    if (i1 == 624) i1 = 0;
    if (i397 == 624) i397 = 0;
  }
  return;
}

uint32_t mt_rand_uint32()
{
  if (Gindex == 0) mt_gen_numbers();

  uint32_t y = MT[Gindex++];
  y ^= y >> 11;
  y ^= (y << 7) & 2636928640u;
  y ^= (y << 15) & 4022730752u;
  y ^= y >> 18;

  if (Gindex == 624) Gindex = 0;
  return y;
}

uint64_t mt_rand_uint64()
{
  uint64_t h = mt_rand_uint32();
  uint64_t l = mt_rand_uint32();

  return (h << 32) ^ l;
}


typedef struct reduce_t
{
  uint64_t *matrix;
  uint64_t  words_per_row;
  uint64_t  row_count;
  int64_t  *row_index;

  uint64_t  column_words;

  uint64_t  W;
  uint64_t  word[10];
  uint64_t  shift[10];

  uint64_t *reduce_table;
} reduce_t;

void display( FILE *io, uint64_t *_matrix, uint64_t words_per_row, uint64_t row_count )
{
  uint64_t (*matrix)[words_per_row] = (uint64_t (*)[words_per_row]) _matrix;

  int64_t  row;
  int64_t  col;
  int64_t  i;

  for( row = 0; row < row_count; row++ )
    {
      for( col = 0; col < words_per_row; col++ )
        {
          for( i = 63; i >= 0; i-- )
            fprintf( io, "%lu", (matrix[row][col] >> i) & 0x01);
        }
      fprintf( io, "\n" );
    }
}

void Reducer( void *argument )
{
  reduce_t *r                       = (reduce_t *) argument;

  int       id                      = loom_thread_id();
  int       size                    = loom_warp_size();
  uint64_t  words_per_row           = r->words_per_row;
  
  uint64_t (*matrix)[words_per_row] = (uint64_t (*)[words_per_row]) r->matrix;
  uint64_t (*reduce)[words_per_row] = (uint64_t (*)[words_per_row]) r->reduce_table;

  int64_t  rows_per_thread          = (r->row_count + size - 1) / size;
  int64_t  row_min                  = id * rows_per_thread;
  int64_t  row_max                  = row_min + rows_per_thread;
  int64_t  i, j;
  int64_t  row;
  int64_t  col;
  int64_t  tag;

  row_max = row_max < r->row_count ? row_max : r->row_count;

  for( i = row_min; i < row_max; i++ )
    {
      if( (row = r->row_index[i]) < 0 )
        continue;

      for( tag = 0, j = r->W - 1; j >= 0; j--)
        {
          tag <<= 1;
          tag  ^= (matrix[row][r->word[j]] >> r->shift[j]) & 0x01;
        }

      for( col = 0; col < r->column_words; col++ )
        matrix[row][col] ^= reduce[tag][col];   
    }
}

// Return rank of matrix & reduce matrix
int64_t parallel_gauss( uint64_t *_matrix, uint64_t words_per_row, uint64_t row_count, uint64_t column_count, uint64_t W )
{
  assert( W <= 10 );

  int64_t  rank = 0;
  uint64_t (*matrix)[words_per_row] = (uint64_t (*)[words_per_row]) _matrix;
  uint64_t (*reduce)[words_per_row] = (uint64_t (*)[words_per_row]) calloc( 1024 * words_per_row, sizeof(uint64_t));
  int64_t  *row_index = malloc( row_count * sizeof(uint64_t) );
  int64_t  column_words = (column_count + 63) >> 6;
  uint64_t column_mask[column_words];
  uint64_t row_list[W];
  uint64_t row_list_size;
  int64_t  row;
  int64_t  col;
  int64_t  i, j, k;

  // Populate row index array
  for( row = 0; row < row_count; row++ )
    row_index[row] = row;

  // Create a bit mask with column_count 1s set
  for( col = 0; col < column_words; col++ )
    column_mask[col] = ~UINT64_C(0);

  if( column_count & 0x3f )
    column_mask[column_count >> 6] = _maskl( column_count & 0x3f );

  // Setup struct to pass instructions to parallel code
  reduce_t r = { .matrix        = &matrix[0][0],
                 .words_per_row = words_per_row,
                 .row_count     = row_count,
                 .row_index     = row_index,
                 .column_words  = column_words,
                 .W             = 0,
                 .word          = { 0, 0, 0, 0, 0, 0, 0, 0 },
                 .shift         = { 0, 0, 0, 0, 0, 0, 0, 0 },
                 .reduce_table  = &reduce[0][0] };

  // Check each row and see if we can use it to reduce 
  for( row = 0; row < row_count;  )
    {
      uint64_t row_min = row;
      uint64_t row_max = (row + W) < row_count ? (row + W) : row_count;

      // Use the next W rows to reduce
      for( row_list_size = 0, row = row_min; row < row_max; row++ )
        {
          uint64_t word;

          // Find word this row
          for( word = 0; word < column_words; word++ )
            if( column_mask[word] & matrix[row][word] )
              break;

          if( word < column_words )
            {
              uint64_t shift = _trailz(column_mask[word] & matrix[row][word]);
              uint64_t mask  = UINT64_C(1) << shift;

              // Use this row to reduce all other rows in [row_min,row_max)
              for( i = row_min; i < row; i++ )
                {
                  if( (matrix[i][word] >> shift) & 0x01)
                    for( j = 0; j < column_words; j++)
                      matrix[i][j] ^= matrix[row][j];
                }

              for( i = row + 1; i < row_max; i++ )
                {
                  if( (matrix[i][word] >> shift) & 0x01)
                    for( j = 0; j < column_words; j++)
                      matrix[i][j] ^= matrix[row][j];
                }

              // Record info
              row_list[row_list_size] = row;      // record each row we are using
              column_mask[word]      ^= mask;     // clear the column mask
              r.word[row_list_size]   = word;     // record the decide word for this row
              r.shift[row_list_size]  = shift;    // record the decide shift for this row

              row_list_size += 1;                 // add one to the active row counter
              rank          += 1;                 // one more row in basis -- increase rank
            }
        }

      if( row_list_size > 0 )
        {
          // Populate reduce table in gray-code order
          uint64_t curr = 0;
          for( i = 1; i < UINT64_C(1) << row_list_size; i++ )
            {
              uint64_t next  = i ^ (i >> 1);
              uint64_t j     = _trailz(curr ^ next);

              for( k = 0; k < column_words; k++) 
                reduce[next][k] = reduce[curr][k] ^ matrix[row_list[j]][k];


              curr = next;
            }

          // Modify row_index to skip reducer rows
          for( i = 0; i < row_list_size; i++)
            row_index[row_list[i]] = -1;

          // Set W
          r.W = row_list_size;
          
          loom_enqueue_parallel( loom_warp_size(), Reducer, &r, 0 );
          loom_wait();

          // Repair row_index
          for( i = 0; i < row_list_size; i++)
            row_index[row_list[i]] = row_list[i];
        }
    }

  free(reduce);
  free(row_index);

  return rank;
}


int main( int argc, char *argv[] )
{
  uint64_t threads = N(7); 
  assert(loom_create( threads, 0 ) == 0);

  uint64_t row_count     = 128;
  uint64_t column_count  = row_count + 127;
  uint64_t words_per_row = (column_count + 63) >> 6;
  uint64_t mask          = column_count & 0x3f ? _maskl( column_count & 0x3f ) : ~UINT64_C(0);
  int64_t  row;
  int64_t  col;

  uint64_t (*matrix)[words_per_row] = (uint64_t (*)[words_per_row]) malloc( row_count * words_per_row * sizeof(uint64_t) );
  
  mt_init( time(NULL) );

  for( row = 0; row < row_count; row++ )
    {
      for( col = 0; col < words_per_row; col++)
        matrix[row][col] = mt_rand_uint64();
      
      matrix[row][words_per_row - 1] &= mask;
    }

  // display( stdout, &matrix[0][0], words_per_row, row_count );

  int64_t rank = parallel_gauss( &matrix[0][0], words_per_row, row_count, column_count, 10 );
  
  fprintf( stderr, "rank = %ld, threads = %d\n", rank, loom_warp_size() );

  // display( stdout, &matrix[0][0], words_per_row, row_count );

  free( matrix );
  assert(loom_destroy( LOOM_CLEANUP ) == 0);

  return 0;
}
