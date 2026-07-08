OPENFLAME {#mainpage}
=========

OPENFLAME is a set of tools designed to ease the burden of writing
distributed and multi-threaded programs. It includes the following
components.  (_Most of the links in this file work only with installed
HTML documentation._)

- [Actimer](../../actimer/html/actimer.html) - Provides high-resolution
  timers with low overhead for internal profiling of applications and other
  libraries.
- [Cases](../../cases/html/cases.html) - Metaprogramming for C: Cases can
  be used to unroll loops and write generic functions that work on
  different datatypes.
- [Chase](../../chase/html/chase.html) - A fast implementation of a Gray code 
  with certain nice properties for stepping through k-subsets of an n-set. 
- [Convey](../../convey/html/conveyors.html)
  [(doxy)](../../convey/html/index.html) - A library for efficiently moving
  data among processes in an tightly coupled distributed-memory computing
  environment.
- [Heap](../../heap/html/heap.html) [(doxy)](../../heap/html/index.html) |
  [flat-heap](../../heap/html/flat-heap.html)
  [(doxy)](../../heap/html/index.html#flat-heap) - Supermacros that supply
  data structures for keeping track of the top M out of N results.
- Headers - see below.
- [Loom](../../loom/html/loom.html) - A simple and highly portable
  framework for shared-memory multiprocessing, built on top of Pthreads and
  C99.
- [Mfile](../../mfile/html/mfile.html)
  [(doxy)](../../mfile/html/index.html) - A lightweight wrapper around the
  mmap system call, intended to access binary data and to serialize data
  structures.
- [MppUtil](../../mpp4/html/mpp_utilV4.html) - Mpp_utilV4 is a framework
  for writing parallel applications on distributed memory machines. It is
  middleware which sits on top of a SHMEM or MPI library.
- [USort](../../usort/html/usort.html) - Provides functions for sorting
  small fixed-length items with fixed-length keys, optimized for uniformly
  distributed keys.
- [Vprof](../../vprof/html/vprof.html)
  [(doxy)](../../vprof/html/index.html) - Provides functions for collecting
  profiling data that can be used with the vpvis visualizer.

In addition it supplies four convenient header files.

- [bitops.h](../../headers/html/bitops.html) - Defines macros and inline
  functions for bit manipulation and other low-level operations.
- [micro64.h](../../headers/html/micro64.html) - Largely a legacy header, but
  still needed by `bitops.h`, it defines fixed-width integer types.
- [multisort.h](../../headers/html/multisort.html) - A supermacro that can define
  a sorting function for any user-specified structure type.
- [xorspp.h](../../headers/html/xorspp.html) - Defines a fast, lightweight
  pseudorandom number generator via inline functions.

Installing OPENFLAME
--------------------

See [INSTALL.md](INSTALL.md).

Using OPENFLAME
---------------

A proper OPENFLAME installation supplies a module file that sets up
environment variables for compiling and linking against OPENFLAME, and for
viewing its manual pages.  Other software can use OPENFLAME through CMake
packages (preferred) or pkg-config files.

### Module

Loading the OPENFLAME module sets up the environment to use OPENFLAME
software.

    module load openflame

### CMake Packages

OPENFLAME provides CMake packages that export targets and
commands so that other programs can easily use them. This
[example CMakeLists.txt](example/CMakeLists.txt) demonstrates a
CMake project that links to MppUtil, USort and Loom, as well as some
of the optional features of some projects.  If MppUtil was built to
support profiling then another executable is built that uses the
MppUtil profiling capabilities.  Similarly, the Loom example builds an
executable that links against Loom (`libloom.a`) and, if it exists, a
second binary that links against the shared Loom library (`libloom.so`).

\include example/CMakeLists.txt

#### CMake Targets

CMake packages expose their interfaces through targets.
OPENFLAME contains the following packages and targets.  The
ones marked "optional" will be present or absent depending on
the chosen [configuration options](INSTALL.md).

- Actimer
    - Actimer::actimer
- Chase
    - Chase::chase
    - Chase::chase_shared (optional)
- Convey
    - Convey::convey
- Heap
    - Heap::heap
- Loom
    - Loom::loom
    - Loom::loom_shared (optional)
- Mfile
    - Mfile::mfile
    - Mfile::mfile_shared (optional)
- MppUtil
    - MppUtil::MppUtil
    - MppUtil::Prof (optional)
    - MppUtil::SortNP (optional)
- Openflame
    - Openflame::headers
- Usort
    - USort::usort
    - USort::usort_shared (optional)
- Vis
    - Vis::vpvis (optional)
- Vprof
    - Vprof::vprof

The following CMake snippet imports Actimer and creates an
executable my_test that links to Actimer.

    find_package(Actimer)
    add_executable(my_test test.c)
    target_link_libraries(my_test Actimer::actimer)

The target Actimer::actimer provides all the information required
to include and link against the Actimer libraries.

#### CMake Commands

The Cases package provides the CMake command
`configure_file_with_cases`, which can be used similarly to CMake's own
`configure_file`, but performs source transformation using Cases.

### PkgConfig

Software can also link to OPENFLAME software through pkg-config
files. For example, to get the link flags for mpp_utilV4:

    % pkg-config --libs mpp_utilV4
    -pthread -L/opt/local/usr/OPENFLAME/3.0.0/lib -lmpp_utilV4 -lm -lactimer -lrt
