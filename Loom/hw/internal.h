#ifndef LOOM_HW_INTERNAL_H
#define LOOM_HW_INTERNAL_H

typedef enum loom_hw_level_t
{
  LOOM_HW_MACHINE,
  LOOM_HW_SOCKET,
  LOOM_HW_CORE,
  LOOM_HW_PU,
} loom_hw_level_t;

// Return integer index for closest hardware component to generic level
int loom_hw_level_index(loom_hw_level_t level);

#endif
