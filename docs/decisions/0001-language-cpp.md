# 0001: C++20 + SDL3, no game engine

- Date: 2026-12-04
- Status: accepted (owner)

## Context

The remake must be identical to the DOS original (bit-exact simulation, pixel-exact UI at 640×480), run on the
player's own game data, and add widescreen, mods and a map editor. Most code is written by AI agents. The planning
review recommended C#/.NET (fewer silent bugs in AI-written code, faster build loop) with C++ and Rust as alternatives.
The owner prefers C++ for the quality and longevity of the end product and accepts a slower development pace.

## Decision

- **C++20** as the baseline (C++23 features only where MSVC, GCC and Clang all support them), **CMake** with presets,
  **vcpkg** manifest with a pinned baseline for dependencies.
- **SDL3** for window, input, audio device and final GPU scaling, used only in the platform module. No engine:
  the game draws into an 8-bit indexed framebuffer like the original.
- Libraries (initial set): SDL3, Lua 5.4 + sol2 (mods, see 0002; Lua 5.5 since ADR 0019), spdlog + cpptrace (logging and crash reports, see
  0003), Catch2 (tests), Dear ImGui (map editor tools and debug overlays only, never the game UI).
- Compilers: MSVC (Windows release), Clang and GCC (Linux/macOS CI).

## Safety net for AI-written C++ (mandatory)

- Modern C++ only: no raw `new`/`delete`, no owning raw pointers, `std::span`/`std::array`/`std::vector`, RAII.
- Fixed-width integer types matching the original (`int16_t`, `uint16_t`, `int32_t`). Wrap-around arithmetic only
  through small helpers that compute in unsigned types (signed overflow is undefined behaviour in C++).
- No floating point in the simulation and format code.
- Warnings as errors (`/W4 /WX`, `-Wall -Wextra -Werror` + selected extras), `clang-tidy` and `clang-format` in CI.
- Every test run also in an **AddressSanitizer + UndefinedBehaviorSanitizer** build; standard-library assertions
  (bounds checks) enabled in debug builds.
- The comparison tests against the original (plan section 6) catch any remaining silent miscalculation.

## Consequences

Slower builds and more setup than C#; in exchange a small native executable, no garbage collector, long-term
stability and the same stack as OpenTTD/OpenRCT2/OpenLoco. The sanitizer and warning gates are part of CI from the
first commit; code that fails them is not merged.
