# Determinism: rules for sim scripts

OpenA4 replays games exactly: the same start, the same player actions and the same mods must give the same game on
every PC, every operating system and after any number of saves and loads. Replays, the save compatibility with the
original game and bug reports depend on it. A **sim script** (`contents.scripts.sim`) runs inside the simulation, so it
has to follow the rules on this page. **ui scripts** only show things and issue player commands, which are recorded
like clicks; the rules below do not apply to them (the full `math` library is there, for example).

`openA4-cli mod check` tests a sim script against these rules: statically (the lint rules of
[mod-check.md](mod-check.md)) and by playing it three times on a test game, once with a save/load in the middle
([mod-check.md](mod-check.md#the-determinism-run)).

## What the sandbox already guarantees

You do not have to think about these; they are why some functions are missing ([scripting.md](scripting.md)):

- The string hash seed is fixed, so `pairs()` over string, number and boolean keys visits them in the same order on
  every PC (for a table built the same way).
- `math` has only functions that are exact everywhere (no `sin`, `log`, `random` ...); `x ^ y` works only with whole
  exponents; floating-point arithmetic is strict IEEE (no fused or fast-math operations).
- No clock, no files, no operating system: `os`, `io`, `debug` and `collectgarbage` do not exist, and the instruction
  budget counts VM instructions, never time.
- Finalizers (`__gc`) and weak tables (`__mode`) are refused: both run when the garbage collector decides.
- Each mod has its own Lua state; errors are deterministic too, so the D5 suspension after 3 errors happens at the same
  moment in every run (the error count is saved).

## The rules

1. **Keep game state in `oa4.storage`.** Only `oa4.storage` (and your mod's random generator) is saved. Locals,
   globals, upvalues and coroutines are lost on save/load: a counter in a top-level `local` starts again from 0 after
   a load, and the loaded game takes another course than the one that was not saved. Use locals only for values
   that never change (`local settings = oa4.mod.settings`) or for caches you rebuild in `game.init` and `game.load`.
   *Lint rule `state-outside-storage`; the save/load run finds every case the lint misses.*
2. **Integers, not floats.** `oa4.storage` refuses floats, effects take integers, and float results can differ in the
   last bit from what a reader expects. Use `//` (integer division) instead of `/`, and per mille or per cent
   integers instead of fractions (`amount * 15 // 1000` for 1.5 %). *Lint rules `float-division`, `float-literal`.*
3. **Randomness only from `oa4.random(lo, hi)`.** It is your mod's own generator, seeded from the game and your mod id
   and saved with the game; it never touches the game's own random numbers. It works in event handlers and
   `game.init`, not in filters. *Lint rule `sim-math` (`math.random`).*
4. **Do not depend on `pairs()` order where it can change.**
   - Tables or functions as keys: their order depends on memory addresses and changes from run to run.
   - `oa4.storage` after a load: the table is rebuilt from the save in sorted key order, so it can be laid out
     differently from the table of the game that was not saved, and `pairs` can visit it in another order.
   - When the order matters (you stop at the first match, you build a list, you pay in turn), use an array with
     `ipairs`, or collect the keys, `table.sort` them and loop over the sorted list. *Lint rule `pairs-storage`.*
5. **Never use addresses.** `tostring()` of a table or function contains a memory address: never use it as a key, in
   storage or in game logic.
6. **Filters are pure.** A filter (`oa4.filter`) may be called any number of times, also on copies of the game when
   the UI asks "what would this cost"; it must return the same value for the same input and change nothing: no
   effects, no random draws, no `oa4.storage` writes, no counters in locals. The game refuses effects and draws in
   filters and, in tests, calls every filter twice to catch hidden state.
7. **`game.load` and `game.save` do not change the course.** `game.load` must not change `oa4.storage` (the change is
   undone); `game.save` runs before every save, also when the player saves and plays on, so any change it makes must
   not affect what happens afterwards. The safest `game.save` does nothing.
8. **Talk to other mods through events.** `oa4.events.emit("<your id>.<name>", ...)` is delivered in the same tick in
   a fixed order; there is no shared global table.
9. **Coroutines** are fine within one call; they are not saved.

## What is allowed

Everything else: tables, strings, `string.format` (sim: `%e %f %g` refuse NaN and infinity), `table.sort` (not
stable, but the same on every system), `require` of your own files, `print` and `oa4.log.*` (logging never feeds back
into the game), reading any game state with the read API.

## When the check finds a difference

`mod check` names the first game hour where the runs differ and what differs (`oa4.storage`, the messages, the cash
or the first differing byte of the game state). Then:

- **"the run saved and loaded ... differs"**: something lives outside `oa4.storage` (rule 1), `game.save` changes
  storage (rule 7) or a loop depends on the `pairs` order of storage (rule 4). Look at the lint warnings first.
- **"the second run differs"**: the script depends on something outside the game: addresses (rule 5), `pairs` over
  table keys (rule 4).
- To see what your mod does hour by hour, log it (`oa4.log.debug`) and run the check with
  `--log-level info,mods.<id>=debug`.
