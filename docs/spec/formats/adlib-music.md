# AdLib music of the English floppy edition (`NW<n>.ADD`, driver `ADLIBM.COM`)

The English floppy edition has no CD audio. Its music is eleven `NW1.ADD` .. `NW11.ADD` files ("ADLM" files) played by
the resident driver `ADLIBM.COM` (the start batch `A4.BAT` runs `ADLIBM`, then the game, then `CLEARDRV`) on an
AdLib/OPL2 chip. This document describes the file format and the driver's sequencer in our own words. Code:
`src/formats` (`adlib_music`, `opl2`), playback in `src/app/src/audio/sound_board.cpp`, reference tool
`original/tools/adlib_trace.py`.

Marks: **verified** = the original driver was run in an x86 emulator on the user's files and the C++ port makes the
identical OPL register writes (tick for tick, register for register: all eleven files for 2,500 ticks, looping and, for 5, 6, 7 and 10, not looping, and a
synthetic song, `tests/formats/adlib_music_test.cpp`); **static** = read from the code, not checked in a running game;
**hypothesis** = not checked.

## Where it comes from

The magic "ADLM" is the one the VGMPF wiki lists for Infogrames' AdLib files (`.ADL`, internals unknown there); the
A-Train IV floppy uses the extension `.ADD`. The driver identifies itself with the signature string "IFGM ADLIB" at
the interrupt handler (the game checks it) and hooks **INT F0h**. No existing player handles this format, so the
file layout and the sequencer were reconstructed from the driver's code (about 1.8 KB of 16-bit code).

## Driver interface (static)

The game calls `INT F0h` with the function in AH (jump table in the driver at 0x0F03):

| AH | Function |
|---|---|
| 0x00 | **tick**: advance every voice by one step (the game calls it from its timer interrupt) |
| 0x02 | stop everything and reset the chip (called once at game start) |
| 0x04 | reset the chip (registers, voices) |
| 0x06 | load a song: DX:SI = the file in memory |
| 0x08 | set the sound-effect bank: DX:SI = file + the word at file offset 0x38 (0 in all music files) |
| 0x0A | voice control: SI = voice mask (0 = all), DX = flags, CX = value; flags 0x2000 volume 0..127, 0x40 stop, 0x80 start, 0x20 loop |
| 0x0C | the same for the sound-effect voices; 0x10 version; 0x12 chip port (default 0x388) |

The floppy's `_.EXE` (the music module at file offset 0x24A..0x25F, segment-relative 0x1F1F) loads `NW%i.ADD` into
memory, then calls AH=6, AH=8 (file + word[0x38], here the file itself), AH=4, AH=0x0A with 0x2000/CX=0x7F (volume
127), and AH=0x0A with 0xA0 (start + loop) or 0x80 (start, no loop).

**Which file, looping (static):** `music_play(n)` (`_.EXE` 24b5c, the same function as ui.md 18.2) loads `NW<n>.ADD`;
n = 5, 6, 7, 10 start **without** the loop flag (they play once and stop), every other n loops forever in the
driver. n = 0 stops. The "speed above 61" rule is the same as on the CD edition (n = 6, 8, 9, 11 are ignored while
the game runs fast), but here the request is dropped *before* the old music is stopped, so the old music keeps
playing. Music numbers 1..4 are the seasons, as in ui.md 18.2.

**Tick rate (static):** the game programs the timer to the divisor 0x4DAE = 19,886 (1,193,182 / 19,886 = 60.0 Hz)
and its timer interrupt calls the registered callbacks, among them the driver's tick, once per interrupt: the
sequencer runs at **60 Hz**. The divisor is only read, never changed, in the executable. Whether a real run keeps
exactly this rate was not measured (hypothesis for the audible tempo; the register traces do not depend on it).

## File layout (verified)

All values little endian.

| Offset | Size | Meaning |
|---|---|---|
| 0x00 | 4 | `ADLM` |
| 0x04 | 4 | 0 |
| 0x08 | 11 x u32 | file offset of the track of voice 0..10, 0 = the voice has no track |
| 0x34 | u16 | file offset of the instrument table (0x3E in all files) |
| 0x36 | 4 | 0 (the sound-effect bank offset at 0x38 is 0, the word at 0x3A is 0) |
| 0x3C | u8 | initial value of OPL register 0xBD (tremolo/vibrato depth, bits 7 and 6; 0 in all files) |
| 0x3D | u8 | non-zero = "melodic only" layout (see below); 0 = rhythm layout |
| 0x3E | 13 x n | instruments; n = (first track offset - table offset) / 13; the tracks follow, back to back |

The eleven voices are the OPL2 layout with the rhythm section: voices 0..5 melodic, 6 bass drum, 7 snare, 8 tom, 9
cymbal, 10 hi-hat. Files NW4, NW7 and NW10 have the "melodic only" flag set and tracks for voices 0..8.

### Instrument (13 bytes)

| Byte | Meaning |
|---|---|
| 0 | tag (always 0x41, not used) |
| 1 | modulator key-scale level (bits 7..6) and level (bits 5..0, 63 = loudest base level) |
| 2 | modulator register 0x20 (AM, vibrato, sustain, KSR, multiple) |
| 3 | register 0xC0 (feedback, connection) of the voice |
| 4 | modulator waveform (register 0xE0) |
| 5 | modulator 0x60 (attack, decay) |
| 6 | modulator 0x80 (sustain level, release) |
| 7 | carrier key-scale level and level (as byte 1) |
| 8 | carrier 0x20 |
| 9 | not used |
| 10 | carrier waveform |
| 11 | carrier 0x60 |
| 12 | carrier 0x80 |

Rhythm voices 7..10 are single operators: only the first group (bytes 1..6) is written to their operator
(snare: carrier of channel 7, tom: modulator of channel 8, cymbal: carrier of channel 8, hi-hat: modulator of channel
7); the driver writes the same bytes the instrument gives, it does not synthesise drum parameters.

### Track events

A track is a sequence of events, each two bytes `op param` (the `wait` event has a third byte), ended by a **single**
byte 0x80 (the "end" event has no parameter; the next track starts right after it). The low 7 bits of the first byte
are the operation, **bit 7 ends the processing for this tick** (in the files the `wait` is always 0x81, all other
events have bit 7 clear except the end).

| op | Name | Meaning |
|---|---|---|
| 0 | end | end of the track: loops back to its start (if the song loops) or stops the voice |
| 1 | wait | param + next byte x 256 = ticks to wait (plus the voice's tempo offset, 0 in the game) |
| 2 | note | key press: bits 3..0 note (0 = C .. 11 = B), bits 6..4 octave (OPL block), bit 7 = key off |
| 3 | instrument | instrument number for the voice |
| 4 | attenuation | volume attenuation of the voice, subtracted from the master volume 127 (0 = full) |
| 5 | fine pitch | signed index into the fine-tune table, 0 = exact pitch (always 0 in the files) |
| 6 | callback | far call into the game; never used by the music files |
| 7..9 | - | no operation |

Every track starts with `02 80 03 i 04 a 05 0` (silent note, instrument i, attenuation a, fine 0) and a `wait`.
A note event always re-triggers, also with the same pitch. The tracks of one song have slightly different lengths
(a few ticks up to some hundred ticks) and each loops on its own, so the voices drift against each other over several
loops exactly as in the original (no common loop point).

## Sequencer (verified against the original driver)

Per voice the driver keeps: a flag word (0x40 stopped, 0x20 loop, 0x02 restart pending), the read position, the wait
counter and its reload value, the current note word, fine pitch, instrument, attenuation, volume (127) and a
"shadow" of what it last programmed (note, instrument, level, fine pitch) so that it only writes changes.

One **tick**, for voices 0..10 in this order:

1. If the voice is stopped, skip step 2. If a restart is pending the read position goes to the track start and events
   are read at once (the counter is not decremented). Otherwise the counter is decremented; when it reaches 0 it is
   reloaded and events are read.
2. Events are read until one has bit 7 set. `wait` sets counter and reload to the 16-bit value. `end` sets the restart
   bit and, when the loop flag is clear, the stopped bit.
3. **Update the chip** for the voice: when the stopped flag changed to "stopped", send a key-off for the last note
   and clear the shadow. Otherwise: program the instrument when it changed (see below), then the levels when
   volume - attenuation (clamped at 0) changed, then, when the note word changed, the note.

**Instrument programming** (per operator, in this order): register 0xC0+channel (only for the modulator of channels
0..8: offsets 0..2, 8..10, 0x10..0x12), 0x60+op, 0x80+op, 0x20+op, 0xE0+op. Operator offsets of the voices: melodic
file 0..8 = (0,3) (1,4) (2,5) (8,0xB) (9,0xC) (0xA,0xD) (0x10,0x13) (0x11,0x14) (0x12,0x15); rhythm file voices 0..6
the same, then snare 0x14, tom 0x12, cymbal 0x15, hi-hat 0x11 (single operator each).

**Levels:** register 0x40+op = (key-scale bits of the instrument byte) | (63 - ((2 x level x volume + 127) / 254)),
the carrier (and a single-operator voice) with volume = 127 - attenuation, the modulator of a two-operator voice with
the master volume 127.

**Notes:** F-number from a table of 12 notes (+25-step fine-tune rows per note), block = octave: register 0xA0+ch =
F-number low byte, 0xB0+ch = block << 2 | F-number high bits | 0x20 (key on). Before a new note register 0xB0+ch is
written with 0 (key off). The base F-numbers are 343, 364, 385, 408, 433, 459, 486, 515, 546, 579, 614, 650 (block 0;
the table row of each note continues up to the next note in 25 steps; the C++ port interpolates the rows because
the files never use a fine pitch, so only the first entry of each row matters).

**Rhythm voices (6..10)** are not keyed through register 0xB0 but through register 0xBD bits (0x10 bass drum, 0x08
snare, 0x04 tom, 0x02 cymbal, 0x01 hi-hat): the driver writes 0xBD with the voice's bit cleared, then (for a note
without the key-off bit) with the bit set. Voice 6 first programs the frequency of channel 6 (without key on). For
the tom (voice 8) the driver programs channel 8 with the note and channel 7 with the note 7 semitones higher (the snare
and hi-hat share channel 7's frequency).

### The driver's reset clears the "melodic only" flag (verified quirk)

The load function stores the file's byte 0x3D, but the reset function the game calls right after loading
(AH=4) sets the driver's melodic flag to 0 again. Effects, seen in the register traces of NW10: for the three "melodic
only" files the instrument table of 9 melodic voices is used and register 0xBD does not enable the rhythm mode, but
the note routing is the rhythm routing: voices 6, 7, 8 are keyed through register 0xBD (which has no effect without
the rhythm mode), so **tracks 6..8 of NW4, NW7 and NW10 are silent in the original** (only 6 voices sound). The
C++ port keeps this, to sound like the original.

## Chip emulation

`Opl2` is an own YM3812 model written for this project (no third-party code, so no new license obligations): two
operators per voice with the four waveforms, feedback, tremolo and vibrato, key scale, a 9-bit envelope (0.1875 dB
steps, rates from the usual shift/increment scheme) and the rhythm section with the noise-based percussion phases.
It is documented in `src/formats/include/oa4/formats/opl2.hpp`. It is not cycle exact; output at 49,716 Hz (the chip's
native rate), mono, duplicated to stereo. The comparison with a reference emulator (DOSBox's OPL) was not done
(hypothesis: it sounds close; timbre details such as the exact envelope curves may differ).

## Not covered

- The sound-effect side of the driver (AH=0x0C and the effect bank at file + word[0x38]); the floppy's digital
  effects are separate files and the music files never use it.
- The host callback (op 6), the tempo offset and the volume fade of the driver (the game never uses them).
- The exact interrupt rate in a running game (see "Tick rate").
