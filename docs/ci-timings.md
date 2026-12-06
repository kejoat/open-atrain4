# Build, test and CI timings

Measured on 2026-12-06 for #59 (faster development loop) and #44 (parallel ctest). Minutes unless marked otherwise.
GitHub-hosted runners have 4 cores (macOS 3); the self-hosted runners ([`ci/runner/`](../ci/runner/README.md)) more.

## CI before

Median of the last 10 green full runs (`push` to `main`, integration batches), all jobs on every run:

| Job | Total | Configure (vcpkg cached) | Build | Tests |
|---|---|---|---|---|
| windows (windows-debug) | 17.4 | 0.8 | 2.2–8.5 | 15.6 |
| windows (windows-asan) | 41.2 | 0.8 | 2.5–9.0 | 38.3 |
| linux (linux-gcc-debug) | 9.8 | 0.3 | 0.6–3.1 | 5.6–8.4 |
| linux (linux-clang-sanitize) | 23.4 | 0.3 | 1.0–5.2 | 19.3–26.0 |
| macos | 11.9 | 0.5 | 1.3–2.0 | 7.1–12.0 |
| package-windows / package-linux (manual runs) | 15.1 / 9.3 | | 14.4 / 8.1 | |
| changes, guard, format, website | < 0.5 each | | | |

Wall time per run: median **41.5** (25–51), set by windows-asan; queue wait about 0.1. Findings:

- The tests took 85–95 % of every job: ctest ran **one test at a time** (CI did not set `CTEST_PARALLEL_LEVEL`). Of
  1,356 Catch2 tests (windows-debug: 937 s in all) the median takes 0.03 s; the 25 slowest (editor fuzzing, unlimited
  catalogue, validator fixtures, HD map) take 667 s.
- CMake scanned every C++20 source for modules (the code has none): 901 build steps instead of 451.
- The sccache statistics showed 0 requests: the server had exited (idle timeout) during the long test step.

## CI after

| Run | Tier | Runners | Wall | windows-debug (build / tests) | linux-gcc-debug (build / tests) | Sanitizer jobs |
|---|---|---|---|---|---|---|
| push, `ci-59-speed` | fast core | GitHub-hosted | **7.5** | 7.4 (1.3 / 5.1) | 5.2 (0.5 / 3.7) | – |
| push, `ci-59-speed-rb` | fast core | self-hosted | **11.6** | 11.4 (4.7 / 3.1), cold sccache | 4.2 (2.3 / 1.4) | – |
| dispatch `full=true` | full | self-hosted | **29.1** | 4.5 (0.5 / 2.9) | 3.0 (0.3 / 2.3) | windows-asan 15.3 (6.8 / 7.5), clang-sanitize 12.6 (4.8 / 7.0); macOS 8.3, packages 8.1 / 7.9 |

The one Windows runner takes the full tier's three Windows jobs one after another (asan, debug, installer: 15.3 + 4.5 +
8.1); with a second Windows runner, or on GitHub-hosted runners, the full tier would end with windows-asan after about
16. sccache now reports its real hit rate (98–99.8 % when warm; the first self-hosted runs started cold).

## Push to main after a fast-forward (#75)

Before: the push to `main` repeated the full tier of the batch run on the identical SHA (about 29 min on all four
self-hosted runners). Now the `changes` job finds the green full run of the same SHA and skips the build, test and
package jobs; the push run only runs `changes`, `guard` and `website` (roughly 1-2 min, hosted runners). Not yet
measured on a real main push; the nightly full run on `main` is unchanged.

## Local (owner PC, 32 threads, shared with other agents' builds; capped at 8 jobs)

| Step | Before | After |
|---|---|---|
| configure (vcpkg from the binary cache) | 17 s; up to 290 s waiting for other agents' vcpkg lock | 15–37 s, no shared lock |
| clean build, cold compiler cache | 182 s (901 steps) | 242 s (451 steps, ccache misses) |
| clean build in a **new worktree**, warm cache | 182 s | **29 s** (424 of 431 compiles from ccache, 98 %) |
| incremental: one `.cpp` / `core/log.hpp` touched | 12 s / 92 s | from the cache when another worktree built it |
| full test suite, `-j8` / `-j16` / shuffled | 135 s (8 jobs) | 197 s / 313 s / passed (machine at 100 % CPU) |
| `-Changed` after a `src/ui` change | full suite | 389 of 1,374 tests |
