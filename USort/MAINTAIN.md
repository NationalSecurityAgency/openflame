This file contains notes to orient a developer or maintainer of USort.
It assumes knowledge of the usort public API, which is documented in the
collection of HTML files rooted at `html/usort.html`.  These may need
to be built first; see `INSTALL.md`.

### Table Of Contents
1. Usort Architecture
2. Source Files
3. Testing and Benchmarking
4. Preparing for Distribution


USORT ARCHITECTURE
------------------

The design of usort (major version numbers 2 and up) separates planning
from execution.  Thus when a client calls `usort_create()` to create a
sorter, the sorter contains a _plan_ for carrying out the sort.  A plan
is a tree of _tactics_, each having its own parameters chosen during the
planning.  The parameters of a tactic usually include one or more
function pointers to _codelets_ that perform the hard work.  There are
about a dozen different tactics and a somewhat greater number of
distinct types of codelets.

Each codelet type exposes a function, whose name begins with
`usort_codelet_`, to select the most appropriate codelet for a job.
Ideally this will be a highly optimized codelet with compiled-in
knowledge of the item size, which word of each item to examine, and the
direction of sorting.  At worst it will be a _generic_ codelet that can
handle all parameters.

Usort does not contain a central module that executes plans.  Instead, each
tactic's `execute()` method is given the relevant portion of the plan and is
responsible for recursively executing any necessary subplans by calling
back into the functions like `usort_execute()` in `execute.c`.


SOURCE FILES
------------

The most important source file for understanding the usort architecture
is `private.h`, which declares almost all of the package-level functions
and data types.  In particular, it defines a usort _task_, which
encapsulates all the information that the planner knows about a sorting
subtask; it defines the methods of a usort tactic; and it defines the
various types of codelets.

Individual tactics are defined in source files named `t_*.c`.  Codelets
are defined in source files named `c_*.c`.  In some cases, a single source
file defines two related tactics or a few related types of codelets.
Codelet source files are generally preprocessed by the script `cases.pl`
to generate families of codelets.  (See the Cases module in OPENFLAME.)
The header file `lowlevel.h`, which mainly contains macros for dealing
with odd-sized items, is likewise expanded by `cases.pl`.

The remaining source files fall into five categories as follows.

a. Major Functions: This category includes code to implement the API and
two command-line tools.  It also includes some core algorithms for
parallel sorting.

* `api.c`, `usort.h`: Implement the public API.
* `execute.c`: Execute subplans serially or in parallel.
* `noloom.h`, `noloomify.h`: Substitute for loom.h and loomify.h in
      non-parallel builds.
* `p_deal.c`: Functions for partitioning data in parallel.
* `partition.{c,h}`: Subroutines for the planning of partition tactics.
* `plan.c`: Construct standard sorting plans.
* `testing.c`: Provide functions for testing whether sorting has been
      done correctly.
* `ubench.c`: A command-line benchmarking tool.
* `utest.c`: A command-line testing tool.

b. Minor Utilities: Various internal data types need their supporting
functions.

* `cpu.c`: Obtain parameters of the hardware platform.
* `counts.c`: Manipulate arrays of counts and thumb indices.
* `mask.c`: Manipulate mask words and arrays.
* `memperm.{c,h}`: Swap and permute chunks of memory.  [These functions
      should be replaced by new types of codelets.]
* `sorter.c`: Create and destroy sorters.
* `task.c`: Access and normalize usort tasks.

c. Legacy Code: The `usortx() code `from version 1 is still part of the
codebase.  It involves `usort.c` and the header file `legacy.h`.  The file
`xtester.c` yields a "fuzzing" tester for `usortx()`.

d. Documentation: The public documentation consists of `doc/usort.pod` and
the other `.pod` files in the `doc/` subdirectory, from which the maintainer
should derive HTML files and man pages using `doc/makefile`.

e. Build Process: The build process is directed by the GNU autotools, so
the essential source files are

* `configure.ac`: Source for `autoconf`.
* `m4/acx_pthread.m4`: A macro needed by `configure.ac`.
* `include/bitops.c`, `include/micro64.h`: Fallback copies of OPENFLAME
      header files.
* `Makefile.am`: Source for `automake`.
* `regression`: A regression test script.
* `usort.pc.in`: Needed to produce a metadata file for pkg-config.

From these, the autotools generate numerous other files to be
distributed, including of course the configure script and the `Makefile`.


JARGON
------

The source code uses certain pairs of words to make distinctions that are
important to USort.

* mobile/sessile: the operation is done _out of place_ / _in place_
* messy/tidy: the item size _is not_ / _is_ a multiple of 8 bytes


TESTING AND BENCHMARKING
------------------------

The `utest` program, used extensively by the regression script, is an
all-purpose tester for the primary (object-based) usort API.  It can
"fuzz" usort with random sorting problems if the `-X` and `-N` options
are given.  For instance,

    ./utest -X -N 1024

would generate 1024 random sorting problems, each using up to 16
threads, and test that usort sorts correctly in each case.  For
reproducibility of the problem parameters and data, if not their
parallel execution, a seed can be specified with `-S`.  Biased data
can be introduced using the `-F` option.

The benchmarking tool for the primary API is called `ubench`.  This tool
currently provides limited control over the sorting task.


PREPARING FOR DISTRIBUTION
--------------------------

To prepare a release of USort outside of OPENFLAME, the following steps are
generally necessary.

* Update documentation
* Update the version number in `configure.ac`
* In the source directory: `autoreconf`
* In the build directory: `make; make check`
* If the project structure is known to be completely unchanged
  (in particular, no source files added or removed): `make dist`
* Alternatively, in the top-level OPENFLAME directory, make a tarball
  via `tar -czhf $HOME/usort.tgz USort`.  The `-h` flag pulls in
  OPENFLAME files like `bitops.h` that USort references by symlinks.

Usually `make distcheck` is wise, instead of `make dist`.  For this,
open a new shell and define the arguments to the configure script (`CC`,
`CFLAGS`, `CPPFLAGS`, `LDFLAGS`) as environment variables.  For example:

    % setenv CC gcc
    % setenv CFLAGS '-std=gnu99 -g -O'
    % setenv CPPFLAGS "-I$HOME/opt/include"
    % setenv LDFLAGS "-L$HOME/opt/lib"

Then, starting in the build directory:

    % <srcdir>/configure --prefix=<somewhere>
    % make distcheck

The result should be a tarball ready for distribution.
