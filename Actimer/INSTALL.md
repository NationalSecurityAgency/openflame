Actimer is normally built as part of a complete OPENFLAME installation, but
it should also be possible to build it separately.

Actimer depends on `bitops.h` and `micro64.h` from OPENFLAME.  To build and
test it using CMake, do the following:

```bash
mkdir build
cd build
cmake -DCMAKE_INSTALL_PREFIX=PREFIX -DBITOPS_DIR=<path> ..
ctest
make install
```

Alternatively, you can configure, make, and make install in the usual GNU
autotools way.  First run `make` in the source directory to build the
documentation.  Then, in a build directory:

```bash
(srcdir)/configure --prefix=PREFIX CC=... CFLAGS=... CPPFLAGS=...
make
make check
make install
```

It wants to install the following pieces:

    in $(prefix)/include:            actimer.h
    in $(prefix)/lib:                libactimer.a
    in $(prefix)/share/doc/actimer:  HTML documentation
    in $(prefix)/share/man/man*:     man page(s)

CMake installations additionally install:

    in $(prefix)/lib/cmake/Actimer   ActimerConfig.cmake
