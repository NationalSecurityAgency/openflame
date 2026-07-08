MppUtil
=======

This package, formally known as `mpp_utilV4`, is a framework for writing
parallel applications on distributed-memory machines.  Its standard
communication model involves one-sided remote memory operations as well as
collectives like reductions, broadcasts, barriers, and all-to-all
transfers.  MppUtil has several purposes, namely:

* For systems that support OpenSHMEM, it provides a friendly interface to
  SHMEM operations, relieving the application of the need to manage
  synchronization arrays, work arrays, and processor teams traditionally
  specified by (start, stride, size) triples.  In place of such teams,
  MppUtil has its own communicator abstraction.

* When SHMEM is not available, MppUtil can be built against MPI, although
  in that case one-sided operations are not available.  A program written
  using only MppUtil collectives and OPENFLAME conveyors (see the Convey
  module) can be portable between SHMEM and MPI systems.

* MppUtil can also be built in non-distributed, "uniprocessor" mode, which
  provides additional flexibility for porting and testing MppUtil-based
  applications.

* MppUtil includes numerous features for convenience in parallel
  programming, including an API for distributing work units to processors
  (`man mpp4_job`), an API for printing while controlling the volume of
  output (`man mpp4_print` and `man mpp4_print_all`), an API for parallel
  file I/O (`man mpp4_file`), and environment settings for debugging
  deadlocks (`man mpp4_barrier`).

MppUtil is integrated with Actimer and, by default, automatically
summarizes timing information at the end of a run.  It is optionally
integrated with Loom and/or Vprof as well.


Documentation
-------------

The documentation for MppUtil is provided as a collection of interlinked
manual pages in both HTML and "man" formats.  The top-level page is called
`mpp_utilV4`, while the other pages have names beginning with `mpp4_`.  You
can also search the documentation for individual functions: for example,
`man mpp_util_init`.


Installation
------------

MppUtil must be built as part of a complete OPENFLAME installation.
Standalone builds of MppUtil are no longer supported.
