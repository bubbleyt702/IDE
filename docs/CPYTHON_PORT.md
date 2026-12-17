# CPython port status

## Target

The IDE runtime target is the latest stable full CPython release that can be built and validated for PlayStation 4. MicroPython is not the target.

## Current status

**Not implemented.** The current native bootstrap does not contain CPython and cannot execute Python scripts.

## Why this is a separate milestone

CPython is a substantial C runtime, not a single source file that can simply be linked into a PS4 application. Its build expects a C11-capable compiler, floating-point behavior, and thread support. Optional standard-library modules also depend on external libraries.

The OpenOrbis toolchain provides a PS4-targeted compiler and system libraries, but that alone does not prove that CPython's configure tests, threading model, filesystem behavior, dynamic loading, or extension-module system will work on the console.

## Porting sequence

1. Pin the selected stable CPython source release.
2. Establish a reproducible cross-build configuration for the OpenOrbis target.
3. Build the interpreter core and required runtime support as static objects/libraries where necessary.
4. Resolve platform assumptions for process, filesystem, time, signals, locale, and threading.
5. Start the interpreter from the PS4 application and run a small local script.
6. Record which standard-library modules are built and which are unavailable.
7. Validate on real PS4 hardware before marking Python support as working.

## Acceptance criteria

- The PS4 application starts without crashing.
- The interpreter reports its actual CPython version on the console.
- A Python source file stored on the PS4 can be executed locally.
- Standard output and Python exceptions are visible in the application output.
- The tested build and console firmware are recorded.

A successful cross-compile alone is not sufficient. Python support remains incomplete until the runtime passes the hardware tests above.
