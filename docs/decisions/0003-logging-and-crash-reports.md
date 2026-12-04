# 0003: Logging and crash reports

- Date: 2026-12-04
- Status: accepted (owner)

## Context

Problems on other players' PCs must be diagnosable from a log file alone: which function failed or crashed, with
which values, and what happened just before. The owner has good experience with old C programs that logged this way.

## Decision

- **Library:** spdlog (levels, async file logging, rotating files) behind a thin own `log` module, so the rest of
  the code never depends on spdlog directly.
- **Levels:** TRACE, DEBUG, INFO, WARN, ERROR, FATAL. Default: INFO for releases, DEBUG for development builds.
  **Per-module levels** (e.g. `sim=trace,render=info`) are changeable without rebuilding: config file, command line
  (`--log-level`, `--log-module`), and an in-game diagnostics menu.
- **Every log line** carries time, level, module, thread and the source location (function, file:line, captured
  automatically with `std::source_location`). Errors always log the relevant values (file name and offset, map
  coordinates, ids, amounts), never just "failed".
- **Context breadcrumbs:** a small RAII guard (`LOG_SCOPE("LoadMap", map_name)`) pushes the current function and key
  values onto a per-thread ring buffer. On a crash or fatal error the report shows the chain of active scopes and
  their values, plus the last N log lines (kept in memory even when the file level is higher).
- **Crash handler:** catches unhandled exceptions, `std::terminate`, and OS-level crashes (Windows SEH / Unix
  signals); writes a stack trace (cpptrace), the breadcrumbs, the last log lines and a game-state summary (edition,
  game date, cash, active options/mods, save hash) to `logs/crash-<time>.txt`, plus a minidump on Windows.
- **Support bundle:** one in-game action / command-line switch zips logs, crash reports, config and mod list (no game
  data, saves only on request) for bug reports.
- **Error handling style:** parsers and the simulation return errors as values (`expected`-style results with context);
  exceptions are caught at module boundaries, logged with context and turned into user-facing messages. Errors are
  never swallowed silently.
- **Determinism:** logging never changes simulation results; TRACE/DEBUG in hot loops is guarded by a cheap level
  check so it costs nothing when disabled.

## Consequences

The `log` module and crash handler are part of the first milestone (M0). Code reviews check that new code logs
errors with location and values and uses scopes in non-trivial functions.
