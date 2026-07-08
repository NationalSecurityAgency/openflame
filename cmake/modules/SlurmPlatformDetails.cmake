# This module will find the node hardware specifics provided by Slurm for
# the configure time argument ($SLURM_PARTITION) or the default queue set
# in Slurm which is shown by an asterisks next to the queue name.
#
# The module assumes the caller has verified that sinfo and exists.
#
# Optional variables to be set at configure time
# SLURM_PARTITION - The queue the user uses to find the hardware details for.
#                   This should be set at configure time, if not the set
#                   the default queue will be used
#
# If successful, this module will set the following variables:
#  - TEST_PARTITION - target queue for interrogation
#                        (Default queue is set if SLURM_PARTITION is not set)
#  - SOCKETS_PER_NODE - sockets available per node
#  - CORES_PER_SOCKET - cores available per socket
#  - THREADS_PER_CORE - threads available per core
#  - CORES_PER_NODE   - cores available per node
#  - THREADS_PER_NODE - threads available per node

cmake_minimum_required(VERSION 3.26 FATAL_ERROR)

# If cache variable $SLURM_PARTITION set on CLI but not passed directly to function
if(SLURM_PARTITION AND NOT TEST_PARTITION)
  set(TEST_PARTITION ${SLURM_PARTITION})
endif()

# Find host's default Slurm partition if no partition is provided
if(NOT TEST_PARTITION)
  execute_process(COMMAND sinfo --noheader --format=%P
                  OUTPUT_VARIABLE sinfo_partitions
                  OUTPUT_STRIP_TRAILING_WHITESPACE)
  string(REPLACE "\n" ";" slurm_partitions "${sinfo_partitions}")
  list(FILTER slurm_partitions INCLUDE REGEX "\\*$")
  list(GET slurm_partitions 0 default_partition)
  string(REGEX REPLACE "\\*$" "" TEST_PARTITION "${default_partition}")
endif()

# Use sinfo to create a flattened list, NODE_DIMENSIONS, of the node's available Slurm
# configurations. The contiguous values of NODE_DIMENSIONS define "triples" for each
# configuration; (SOCKETS_PER_NODE, CORES_PER_SOCKET, THREADS_PER_CORE)
execute_process(COMMAND sinfo --noheader --exact --format "%X;%Y;%Z" -p ${TEST_PARTITION}
                OUTPUT_VARIABLE NODE_DIMENSIONS)
string(STRIP "${NODE_DIMENSIONS}" NODE_DIMENSIONS)
string(REPLACE "\n" ";" NODE_DIMENSIONS "${NODE_DIMENSIONS}")

# Unpack the first (default) triple of node dimensions
list(POP_FRONT NODE_DIMENSIONS SOCKETS_PER_NODE)
list(POP_FRONT NODE_DIMENSIONS CORES_PER_SOCKET)
list(POP_FRONT NODE_DIMENSIONS THREADS_PER_CORE)

# Warn if alternative configurations are defined
if(NODE_DIMENSIONS)
  message(WARNING
    "Multiple node configurations were found for partition ${TEST_PARTITION}! "
    "Creating ${test_name} test using:\n  "
    "SOCKETS_PER_NODE = ${SOCKETS_PER_NODE}\n"
    "CORES_PER_SOCKET = ${CORES_PER_SOCKET}\n"
    "THREADS_PER_CORE = ${THREADS_PER_CORE}"
  )
endif()

math(EXPR CORES_PER_NODE "${CORES_PER_SOCKET} * ${SOCKETS_PER_NODE}")
math(EXPR THREADS_PER_NODE "${THREADS_PER_CORE} * ${CORES_PER_NODE}")
