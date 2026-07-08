USort
=====

The USort library provides functions intended for sorting small
fixed-length items with fixed-length keys.  When the keys are uniformly
distributed, the sorting can be especially efficient.  Sorting can be
in-place or out-of-place, stable or unstable, and serial or parallel.
Shared-memory parallel sorting is supported by means of Loom.

USort is designed to conserve both scratch memory and memory bandwidth
while respecting cache limitations.  Its workhorse algorithms are radix
sort and radix-exchange sort.

The primary interface to USort is object-oriented.  You first call
`usort_create()` to create a _sorter_ for items of a given size and
shape, using a given number of threads.  Various options can be provided
here, such as a demand that the sort be stable (items with equal keys
stay in their original order), or a hint that the key distribution will
be uniform.  To use the sorter, you pass the sorter to `usort_sort()`
or `usort_sort_expert()` along with the array of items to be sorted.
You can provide either of these functions with scratch space; if you do
not, then the function will allocate any necessary space and deallocate
it before returning.  The same sorter can be used many times.  When you
are finished with a sorter, you dispose of it by calling
`usort_destroy()`.  The intent of this design is that `usort_create()`
may spend some time choosing the best sorting algorithm and setting
various internal parameters.

For convenience and backward compatibility, USort also provides a few
single-threaded sorting functions that can be called without first
creating a sorter.  The most general of these is `usortx()`.

Documentation
-------------

USort is documented in a small collection of manual pages, provided in both
HTML and "man" format.  The top-level page (`man usort`) includes a brief
summary of the entire API.  The distribution also includes some information
about the [internals of USort](MAINTAIN.md).

Installation
------------

Although USort is normally built as part of OPENFLAME, it is possible to
distribute and build it separately using the [GNU autotools](INSTALL.md).
