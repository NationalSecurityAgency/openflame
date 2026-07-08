// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Implements internal functions related to sort masks.


#include "private.h"


/*** MASK OPERATIONS ***/

PRIVATE int
mask_words(const usort_task_t* task)
{
  return (task->s_item + 7) >> 3;
}

PRIVATE usort_bitfield_t
mask_top_field(const usort_task_t* task, int span)
{
  int word = mask_first_word(task);
  return (usort_bitfield_t){ .span = span,
      .low = (word << 6) + 64 - _leadz(task->mask[word]) - span };
}

PRIVATE usort_splitfield_t
mask_top_split(const usort_task_t* task, int power)
{
  int word = mask_first_word(task);
  return (usort_splitfield_t){ .power = power, .word = word, .mask = task->mask[word] };
}

PRIVATE int
word_initial_run(uint64_t m)
{
  int j = _leadz(m);
  return _leadz(m ^ (~UINT64_C(0) >> j)) - j;
}

PRIVATE int
mask_initial_run(const usort_task_t* task)
{
  for (int i = 0; i < task->n_words; i++)
    if (task->mask[i])
      return word_initial_run(task->mask[i]);
  return 0;
}

PRIVATE int
mask_density(const usort_task_t* task)
{
  int d = 0;
  for (int i = 0; i < task->n_words; i++)
    d += _popcnt(task->mask[i]);
  return d;
}

PRIVATE void
mask_truncate(int n, int w, uint64_t mask[])
{
  for (int i = 0; i < w; i++) {
    uint64_t m = mask[i];
    int64_t d = _popcnt(m);
    if (n <= 0)
      mask[i] = UINT64_C(0);
    else if (n < d) {
      int64_t j = 0;
      for (int64_t c = 0; j < 64 && c < d-n; j++)
        c += (m >> j) & 1;
      mask[i] = m &~ ((UINT64_C(1) << j) - 1);
    }
    n -= d;
  }
}

PRIVATE int
word_runs(uint64_t m)
{
  return _popcnt(m & ~(m << 1));
}

PRIVATE int
mask_runs(int w, const uint64_t mask[])
{
  int runs = 0;
  for (int i = 0; i < w; i++)
    runs += word_runs(mask[i]);
  return runs;
}

PRIVATE int
mask_gaps(int w, const uint64_t mask[])
{
  while (w > 1 && mask[w-1] == 0)
    w--;
  int gaps = 0;
  for (int i = 0; i < w; i++)
    gaps += (mask[i] == 0);
  return gaps;
}

PRIVATE int
mask_trim_bytes(const usort_task_t* task)
{
  uint64_t m = task->mask[0];
  if (m == 0 || task->n_thumb == 0)
    return 0;
  if (!BIGEND && task->n_words == 1)
    m <<= 8*(8-task->s_item);
  int run = word_initial_run(m);
  return (_leadz(m) + MIN(run, task->n_thumb)) >> 3;
}

PRIVATE int
mask_first_word(const usort_task_t* task)
{
  int i;
  for (i = 0; i < task->n_words-1 && !task->mask[i]; i++)
    ;
  return i;
}

PRIVATE int
mask_last_word(const usort_task_t* task)
{
  int i;
  for (i = task->n_words-1; i > 0 && !task->mask[i]; i--)
    ;
  return i;
}
