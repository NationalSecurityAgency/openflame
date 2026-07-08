Sometimes one has a general piece of code that could run much faster if the
compiler knew in advance the value of some parameter.  This problem arises
when sorting or doing multiprecision arithmetic on items of a few words
each, where one would like to unroll every loop over the words in an item.
One would like to tell the compiler to create special-case code for certain
common values of the parameter, without manually replicating the source
code, which would create a maintenance headache.  In C++, templates provide
a flexible solution, but in straight C the solutions are more awkward and
involve separating out the relevant code into its own source file, inline
function, or macro.

The `cases.pl` script provides another approach.  Although relying on a
nonstandard pre-preprocessor (to be run prior to the C compiler and its
preprocessor) is not ideal either, it has the advantage that one can wrap
an existing block of code in `#ifcases` ... `#endcases` and see immediate
performance gains, without having to refactor one's code.  Similarly, you
can write generic code to be compiled for different primitive data types.
The script performs simple-minded replication and substitution operations
on the source code and expects the compiler to perform any optimizations
that become available.  At present, some directives understood by
`cases.pl` emit C syntax so it is most useful for C or C++ code.

Documentation is provided in the form of Perlpod embedded in the `cases.pl`
script.  The installation process converts it into a manual page and HTML.
