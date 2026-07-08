Installing OPENFLAME
====================

The recommended way to build OPENFLAME is to retrieve a release tarball
from GitLab (in the left sidebar, go to Deploy > Releases).  Alternatively,
a developer can clone the repository and build from either the `main` branch
or any branch of interest.


Build Process
-------------

OPENFLAME is built with CMake (requires minimum version 3.14).
When possible, it is recommended to use the Ninja build tool
(`ninja-build` on RHEL/CentOS, `ninja` elsewhere):

    mkdir build
    cd build
    cmake -G Ninja /path/to/openflame/src
    ninja
    ninja install

Otherwise, build with the GNU Makefile backend:

    mkdir build
    cd build
    cmake /path/to/openflame/src
    make -j
    make install

OPENFLAME requires an out-of-place build.  That is, the build
directory cannot be the source directory.

### Configuration Options

The following configuration options (and their defaults) are
shown with their associated project.

- CMake
  - `CMAKE_INSTALL_PREFIX(/usr/local)`: Directory in which to install OPENFLAME
  - `BUILD_TESTING(ON)`: Build project tests
- Openflame
  - `BUILD_SHARED(ON)`: build shared libraries for Mfile, USort, and Loom
  - `BUILD_DOCUMENTATION(OFF)`: build documentation
  - `MODULE_INSTALL_PREFIX($CMAKE_INSTALL_PREFIX/modules/openflame)`:
    Directory where the OPENFLAME module files are installed.
  - `OPENFLAME_TARGET_ARCH(native)`: CPU target architecture for compiling
- Openflame Testing
  - `ENABLE_VALGRIND(ON)`: Enable testing with Valgrind for all projects
    that support it
  - `TESTING_NODES`(16): Number of nodes used to run tests on.
  - `TESTING_PES_PER_NODE(-1)`: Number of Processing Element(s) (PEs) per node,
    the default (-1) will utilize a PE per core. This option may not be ideal
    on some platforms with larger
    (128+) core counts. This depends on the SHMEM implementation.
  - `SLURM_PARTITION("")`: If set, ctests will be run in the specified
    Slurm partition (if available), if not set, the default queue
    (denoted by an * in the `sinfo` output) will be used.
- Convey
  - `CONVEY_WITH_MPP(OFF)`: Build Convey using MppUtil as the communication backend
  - `CONVEY_WITH_MPI(OFF)`: Build Convey using MPI as the communication backend
  - `CONVEY_WITH_SHMEM(OFF)`: Build Convey using SHMEM as the communication backend
  - `CONVEY_COMM_NONE(OFF)`: Build Convey without a communication backend
  - If none of the above `CONVEY_WITH_*` or `CONVEY_COMM_*` options are specified as ON,
    CMake will autodetect the preferred configuration.
  - `CONVEY_BUFFER_SIZE(OFF)`
  - `CONVEY_ENABLE_NONBLOCKING(ON)`: Enable nonblocking put operations (if available)
  - `CONVEY_ENABLE_PROFILING(OFF)`: Enable profiling
  - `CONVEY_TARGET_ARCH(native)`: CPU target architecture for compiling
    Convey; most useful for cross compilation
- Loom
  - `LOOM_USE_JEMALLOC(OFF)`: Build jemalloc for use by Loom, which improves
    performance of fine-grained tasking and also makes jemalloc available to
    applications. This option requires a local version jemalloc to be installed
    with the following preferences:

    ```
      configure
      --enable-autogen
      --prefix=$INSTALL_PREFIX
      --with-rpath=$INSTALL_PREFIX/lib
      --with-jemalloc-prefix=je_
      --disable-libdl
      --enable-static
    ```
Explanation of required settings:

- `--with-jemalloc-prefix=je_`: Loom uses `je_`-prefixed symbols to refer to the Jemalloc API

    The path for Jemalloc and be provided by declaring `JEMALLOC_ROOT` with the path to the
    Jemalloc root directory.

    If this option is turned on, then any application
    that uses Loom must arrange to link with `-ljemalloc`, but this will happen
    automatically if the application expresses its Loom dependency via either
    a CMake package or pkg-config as described above.

- MppUtil
  - `MPP_USE_SHMEM(OFF)`: Build MppUtil using OpenSHMEM as the communication backend
  - `MPP_USE_MPI(OFF)`: Build MppUtil using MPI as the communication backend
    (MppUtil cannot use both MPI and SHMEM)
  - `MPP_SINGLE_NODE(OFF)`: Build MppUtil for a single node (i.e., no MPI or SHMEM)
  - If none of the above `MPP_*` options are specified as ON, CMake will
    autodetect the preferred configuration.
  - `MPP_ENABLE_SORTNP(ON)`: Enable the MppUtil::SortNP library for (mostly)
    in-place parallel sorting
  - `MPP_ENABLE_LUSTRE(ON)`: Enable Lustre API support
  - `MPP_ENABLE_PROFILING(ON)`: Enable the MppUtil::Prof library for
    profiling parallel applications
- USort
  - `USORT_ENABLE_PARALLEL(ON)`: Enable parallel sorting in USort; requires Loom
  - `USORT_ENABLE_PROFILING(OFF)`: Enable support for profiling; requires Actimer
  - `USORT_CACHEKB(1024)`: Cache size per core (in KiB)
- Vis
  - `VPROF_ENABLE_VIS(OFF)`: Enable the profiling visualizer, vpvis

### Developer Options

- Openflame
  - `OPENFLAME_PROJECTS`: If specified, tells CMake to build only the given
    projects (a semicolon-separated list), in the given order.  For
    example, `-DOPENFLAME_PROJECTS='headers;Chase'`.  This option is
    provided for convenience when working on a specific project, if
    repeatedly building all of OPENFLAME is too slow or irksome.
    Dependencies must be respected and prepended to the list.  For instance
    MppUtil depends on Actimer and Loom, and many projects depend on the
    headers.  Tests of a specific project may require additional parts
    of OPENFLAME to be built.
- Convey
  - `CONVEY_CFLAGS(-Wall;-Wno-parentheses;-Wno-unused;-Wwrite-strings)`:
    Semicolon-delimited list of compiler flags, primarily for control of warnings
- MppUtil
  - `MPP_CFLAGS(-Wall)`: Semicolon-delimited list of compiler flags,
    primarily for control of warnings

### CMake Gotchas

- If a build is initially configured without setting
  `CMAKE_INSTALL_PREFIX`, one can update this after the fact by running:

      cmake -DCMAKE_INSTALL_PREFIX=/path/to/install /path/to/build

  However, this will *not* also update `MODULE_INSTALL_PREFIX`, which
  (likely) also should be set:

      cmake -DMODULE_INSTALL_PREFIX=/path/to/modules /path/to/build


Testing
-------

The `ctest` tool can be used to execute OPENFLAME tests, however,
some tests (e.g., MppUtil, Convey) may require—depending on the build
configuration—parallel launch and execution on the compute nodes of
an HPC system. The number of nodes (`TESTING_NODES`) and PEs
per node (`TESTING_PES_PER_NODE`) are set at configure time. See options above
for more details. The MppUtil and Convey tests will scale with the allocation
set at configure time. If the number of nodes or PEs are too high, the tests
will time out. This can be platform dependent (core count, memory, network, etc.).

To run the tests using `ninja`:

    # Execute the Actimer, Loom, and USort tests on a single node:
    salloc -N 1 env ninja Actimer/test Loom/test USort/test

    # Execute the parallel MppUtil and Convey tests on 4 compute nodes:
    salloc -N 4 env SHMEM_SYMMETRIC_SIZE=2G ninja MppUtil/test Convey/test

To run the tests using `make`:

    # Execute the Actimer, Loom, and USort tests with a single node:
    salloc -N 1 make -C Actimer test
    salloc -N 1 make -C Loom    test
    salloc -N 1 make -C USort   test

    # Execute the parallel MppUtil and Convey tests on 4 compute nodes:
    salloc -N 4 env SHMEM_SYMMETRIC_SIZE=2G make -C MppUtil test
    salloc -N 4 env SHMEM_SYMMETRIC_SIZE=2G make -C Convey  test

To run the tests with `ctest`:

    # Execute the Actimer, Loom, and USort tests on a single node:
    salloc -N 1 env ctest --output-on-failure -R "^Actimer|Loom|USort"

    # Execute the parallel MppUtil and Convey tests on 4 compute nodes:
    salloc -N 4 env SHMEM_SYMMETRIC_SIZE=2G ctest --output-on-failure -R "^MppUtil|Convey"
