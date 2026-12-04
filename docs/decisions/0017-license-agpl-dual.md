# 0017: License AGPL-3.0-only with commercial licenses

- Date: 2026-12-04
- Status: accepted (owner)

## Context

The project started under GPL-3.0 (2026-12-04). The owner wants it open source for the community and, at the same
time, a say in commercial use of it.

## Options considered

- **GPL-3.0 + commercial license:** simple, but network use (hosted services) is not covered.
- **AGPL-3.0 + commercial license:** like GPL, plus source offer for network use; companies that avoid AGPL ask for a license.
- **PolyForm Noncommercial:** forbids commercial use, but is not open source (OSI) and hinders community use.
- **BSL (Business Source License):** time-delayed open source, not open source in the meantime; more complex.

## Decision

- **AGPL-3.0-only** for all own code and documentation (`LICENSE`, `vcpkg.json`, website).
- **Commercial licenses** on request from the copyright holder ([`COMMERCIAL.md`](../../COMMERCIAL.md)).
- **Simple project CLA** for contributions ([`CONTRIBUTING.md`](../../CONTRIBUTING.md)): contributors keep their
  copyright and grant the owner the right to relicense, which dual licensing needs.
- Versions published before 2026-12-04 remain available under GPL-3.0. The original game's data is never covered.

## Consequences

- Network use is covered by the AGPL; companies that want to avoid AGPL obligations need a commercial license.
- Dual licensing works only while the owner holds the relicensing rights, hence the CLA.
- Dependencies are compatible with AGPL-3.0 (checked against the vcpkg port metadata, 2026-12): SDL3 (zlib plus
  MIT/Apache-2.0/BSD-3-Clause parts), Dear ImGui, spdlog, fmt, cpptrace (MIT), Catch2 (Boost Software License 1.0),
  libFLAC/libogg/zstd (BSD-3-Clause), zlib, libdwarf (LGPL-2.1, pulled in by cpptrace on Linux), Astro/Starlight
  (MIT); Lua (MIT) once added.
- Third-party files keep their own license. Text is not legal advice; legal review is recommended before commercial
  contracts.
