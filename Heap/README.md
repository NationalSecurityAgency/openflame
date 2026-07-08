Heap
====

This module provides data structures for retaining the best N items,
according to some criterion, from a stream of items of a user-defined type.
The module consists of two "supermacros": header files `heap.h` and
`flat-heap.h` that a C program can include after defining the desired type
and comparison operations via preprocessor symbols.  The header file then
defines functions that create, destroy, and operate on the data structure;
no library is involved.

The difference between `heap.h` and `flat-heap.h` is that for `heap.h`,
each item must have two parts, an "index" and a "score", and comparisons
are primarily done on the score, whereas for `flat-heap.h`, each item is a
single thing, and comparisons operate on the whole item.  Using `heap.h`
could sometimes be more efficient, but `flat-heap.h` is simpler and is
typically preferred.

Documentation is provided in two forms:
* Manual pages (`man heap.h` and `man flat-heap.h`), which are also
made available as HTML.
* Doxygen documentation of the API, produced by instantiating the
supermacros with examples from the `example/` directory.
