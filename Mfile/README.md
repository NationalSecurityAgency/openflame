Mfile
=====

The mfile library provides a lightweight wrapper around the `mmap()` system
call.  Its intended uses are to access binary data and to serialize data
structures.  It allows a file, or a portion of a file, to be regarded as an
array of items of any desired type, with either read-only or read/write
access.  Between calls to `mfile_open()` and `mfile_close()`, one can
change the data type and the portion of the file being accessed.

Two forms of documentation are provided:
* A manual page (`man mfile`), also available in HTML form
* Doxygen documentation of the API
