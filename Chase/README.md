Chase
=====

This module supplies a fast implementation of a Gray code with various nice
properties for stepping through k-subsets of an n-set.  The algorithm is
originally due to Phil Chase.

These functions implement a constant density Gray code with parameters
defined by `n`, the total number of elements in the set and `k`, the size
of the subsets to enumerate.

The documentation consists of a manual page (chase), which is also provided
in HTML format.  Chase provides a CMake package (installed in
`lib/cmake/Chase/`) and pkg-config files (installed in `lib/pkgconfig/`)
which describe how to use the library.

## Notes

- Chase is normally installed as part of OPENFLAME.
- You must link with `-lchase`.
- A property of this Gray code is that the elements being added and deleted in
each step are always either 1- or 2-apart. That is, abs(rem-add) = 1 or 2.
