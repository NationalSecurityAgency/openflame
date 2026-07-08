USort Library: Installation Instructions
========================================

The USort package can be built outside of OPENFLAME if desired.  It ships
with build files for the GNU autotools, so the installation sequence is
standard.  Having unpacked the tarball into a source directory, change to a
different build directory if desired and issue these commands:

    <source-directory>/configure <options>
    make -j
    make check
    make install

The only things to worry about are the configure options.  A full build of
USort depends on Loom for parallelism, Actimer for profiling, and the
header files `micro64.h` and `bitops.h`.  Any or all of these dependences
can be omitted, however.

SIMPLIFIED BUILD
----------------

To build a single-threaded USort library with no dependencies, supply
the configure options `--disable-parallel` and `--disable-planning`, and set
the installation location with `--prefix=/some/absolute/path`.  Programs,
headers, libraries, and documentation will be installed in the `/bin`,
`/include`, `/lib`, and `/share` subdirectories of this location.  You need
not bother to find copies of `micro64.h` and `bitops.h`: if necessary, the
build process will use its own versions.  (In fact you may need to avoid
picking up older versions from elsewhere.)  The internal copy of `bitops.h`
may be somewhat out of date but it's unlikely to matter.

FULL BUILD
----------

For a full-featured build of USort, supply the configure option
`--enable-profiling`, and tell the script how to locate all the
dependencies of USort.  These dependencies are:

    bitops.h
    micro64.h
    actimer (header and library)
    loom (header and library)

These files and packages are part of OPENFLAME.  Your configure options
should include:

    --prefix=/absolute/path/to/root/of/install \
    CFLAGS="<compiler options>" \
    CPPFLAGS="-I<somewhere> -I<somewhere-else>" \
    LDFLAGS="-L<somewhere> -L<somewhere-else>"

where the <compiler options> are chosen for high optimization and the
<somewhere>s point to the directories containing the header files
(`bitops.h`, etc.) and libraries (`libactimer`, `libloom`) respectively.
For instance, the <somewhere>s might be `/usr/local/include/OPENFLAME` and
`/usr/local/lib/OPENFLAME`, and the <somewhere-else>s might be
`$HOME/opt/include` and `$HOME/opt/lib` if you have built your own copy of
Loom or Actimer.

FOR MORE INFORMATION
--------------------

    <source-directory>/configure --help=short
