Actimer
=======

Actimer ("activity timer") is a lightweight, portable library for timing
portions, a.k.a. _activities_, of a C program and accumulating the timings.
Where possible, it uses platform-native high-resolution timers to enable
accurate timing of small blocks of code.  It supports a notion of _work
units_ (e.g., function calls or loop iterations) so that the final summary
can report time per unit of work.  It also has a notion of _detail_, akin
to the verbosity levels that many programs provide for debugging, which
lets you leave fine-grained timing calls in your code but disable the most
detailed timers at run time and minimize their overhead.

Each source file, or related collection of source files, can declare itself
an Actimer module.  Each such module has its own collection of timers -- in
effect, its own timer namespace.  Actimer also understands Pthreads and has
facilities for accumulating timings across threads; often this happens
automatically when the threads exit.

Basic Usage
-----------

To use Actimer, place the following directives in your C file, and then
link against `libactimer`.  Both compilation and linking should use the
appropriate option to ensure that Pthreads work: usually `-pthread`.

    #define ACTIMER_MODULE_NAME some_token
    #include <actimer.h>

The next step is to assign timer numbers to the different activities in
your module.  Timer numbers are small nonnegative integers.  You can
place literal timer numbers in your Actimer calls, but for code
readability and more informative output we recommend defining an
enumeration like this

    enum timers_e { setup, mainloop, cleanup };

and using the enumeration constants instead.  Now place calls to
`actimer_start()` and `actimer_stop()` in your code, and at the end of the
program call `actimer_get_data()` and/or `actimer_summarize()` to see the
results.  Actimer is self-initializing.

Actimer allows multiple timers to be running simultaneously, but their use
must be properly nested.  That is, if you start timer B while timer A is
running, then you must stop timer B before stopping timer A.  Thus
`actimer_start()` pushes a timer onto the stack of running timers,
`actimer_stop()` pops a timer off the stack.

Documentation
-------------

For further details, consult the `actimer` manual page.  The OPENFLAME
documentation provides this page in both HTML and traditional "man" format.
