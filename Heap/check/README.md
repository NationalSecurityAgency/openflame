A brief explanation of the testing process:
- Each test program generates heap inserts in a deterministic fashion.
- The bottom of each C file contains the expected output of the executable.
- The python harness `make-check` extracts the expected output, runs the
  compiled code, and checks for string agreement.
