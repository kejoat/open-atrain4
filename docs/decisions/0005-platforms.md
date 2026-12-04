# 0005: Platforms: Windows and Linux first, macOS optional

- Date: 2026-12-04
- Status: accepted (owner)

## Decision

- **Windows** (10/11, x64) and **Linux** (x64, current mainstream distributions) are the target platforms: built and
  tested in CI on every change, release packages for both, tested by the owner.
- **macOS** is optional: kept compiling in CI as long as it costs little (SDL3 and the chosen libraries support it),
  but no release packages and no testing promise. Contributions welcome.
- Platform-specific code stays in the platform module (SDL3) and the crash handler; everything else is portable C++.

## Consequences

CI matrix: Windows (MSVC), Linux (GCC and Clang, incl. sanitizer builds), macOS (Clang, build + unit tests only,
allowed to fail without blocking). Release artifacts: Windows installer + zip, Linux package/AppImage (format decided
in M10).
