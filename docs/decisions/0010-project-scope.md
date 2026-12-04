# 0010: Project scope, naming and repository

- Date: 2026-12-04
- Status: accepted (owner)

- **Personal project:** developed for the owner; others may use it under the project license (GPL-3.0 then; AGPL-3.0 since 2026-12-04, ADR 0017), but there is no community process
  (no contribution workflow, issues/PRs may go unanswered; the README says so). Build instructions and coding standards
  are documented so the project stays reproducible.
- **Layout:** remake code in `src/`, tests in `tests/` at the repository root; `original/` stays the reference setup.
- **Name:** neutral product and binary name **OpenA4** (no trademark in binary names); the repository keeps its name
  `open-atrain4`.
- **Videos** (intro, James Coburn messages, win/lose videos, news clips; MUX format, still undecoded): not needed for
  1.0. The remake behaves as if the player pressed Esc; playback is an optional later milestone.
- **CI with game data** (a GitHub runner on the owner's PC running the tests that need the original files): later;
  until then those tests run locally with one command.
