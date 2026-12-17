# IDE

<p align="center">
  <strong>A native development environment for PlayStation 4.</strong><br>
  A VS Code-inspired workspace, built for the console.
</p>

<p align="center">
  <em>Write code. Run projects. Build on PS4.</em>
</p>

---

## What is IDE?

IDE is an open-source homebrew project aiming to bring a practical coding environment directly to jailbroken PlayStation 4 consoles.

The project is designed around a familiar editor workflow: a project and file explorer, a central code editor, and an integrated output area. The runtime target is **full CPython**, not MicroPython.

## Project principles

- Native PS4 homebrew built with the OpenOrbis toolchain.
- A VS Code-inspired interface designed for controller and keyboard input.
- Local project and source-file management.
- Full CPython runtime as the Python target.
- Clear error reporting and an integrated program output view.
- Small, testable milestones instead of unnecessary feature releases.

## Python

The target is the standard CPython implementation. The project aims to track the latest stable CPython release that can be ported and validated for the PS4.

A desktop CPython build is not a PS4 runtime. The interpreter must be adapted to the OpenOrbis environment and tested on real hardware before Python support can be called functional. Standard-library availability will depend on the port and its supported system interfaces.

## Platform and build environment

- **Platform:** PlayStation 4
- **Application:** Native homebrew
- **SDK/toolchain:** OpenOrbis PS4 Toolchain
- **Primary runtime target:** Full CPython

A compatible jailbroken PS4 and the required homebrew environment are needed to run development builds. Firmware compatibility is only claimed after testing.

## Development status

This project is under active development. Features may be incomplete, experimental, or not yet implemented. A successful compiler build does not by itself prove that an application works on a PS4.

The first milestone focuses on establishing a reliable native application foundation and validating the Python runtime path.

## Contributing

Focused bug reports, portability research, and code contributions are welcome. Please keep contributions aligned with the current milestone. Avoid adding unrelated features before the core application and runtime are reliable.

When reporting a problem, include your PS4 model, firmware, the build you tested, reproduction steps, and any available error output.

## License

A project license will be declared when the repository's licensing terms are selected.
