# PAK: the archives of the floppy installers

The floppy releases (English v1.122, German v1.06) ship the game in `*.PAK` archives that the installer unpacks with
`UNPAK.EXE` (Turbo C, with an "explode" routine). This is our own description from reverse engineering (ADR 0009):
the layout was read from the archives, the compression identified by its tree descriptions and the strings of
`UNPAK.EXE`, and the whole decoder checked by unpacking every archive of the English v1.122 disks and comparing each
file with an installed copy of the same release (all 551 game files equal; only the settings file `DIP.DAT`, which
the game rewrites, differs). Issue #302. Marks: *(verified)* = checked as above; *(hypothesis)* = not checked.

## Disks and parts *(verified)*

| Disk | Files |
|---|---|
| 1 | installer (`INSTALL.BAT`, `DINSTALL.EXE`, `WINSTALL.EXE`, `INSTALL.OPT`, `PAKINST.BAT`, `UNPAK.EXE`, icons, PIFs, `VER`, readme), `DEXENP.PAK` (the game program), `DOTH.PAK` (the other game files), `MAP1.PAK`..`MAP5.PAK`, the first part of `PHOTO.PAK` |
| 2 | `TITRE.PAK`, the second part of `PHOTO.PAK` |
| 3 | the last part of `PHOTO.PAK`, the first part of `D256.PAK` |
| 4 | the second part of `D256.PAK` |
| 5 | the last part of `D256.PAK`, `INSTALL.BAT` again |

An archive larger than the free space of a disk continues on the next disk under the same name; the parts
concatenated in disk order (volume labels `DISK1`..`DISK5`) are the archive. Every offset below is an offset into
that whole archive.

`PAKINST.BAT` (after `DINSTALL` copied the files) creates `MAP01`..`MAP05` and `SAV01`..`SAV10`, unpacks
`MAP<n>.PAK` inside `MAP0<n>`, the other archives into the game folder, then joins `TOTO00.VO` + `TOTO01.VO` +
`TOTO02.VO` into `FINFO15.VOC` (a binary copy) and deletes the parts and the archives.

## Archive *(verified)*

All values little-endian.

| Offset | Size | Meaning |
|---|---|---|
| 0 | u32 | 0 |
| 4 | u32 × n | file offset of each entry; the first one equals the table size `4 + 4 n`, so it gives n |

Each entry runs from its offset to the next one (the last to the end of the archive):

| Offset | Size | Meaning |
|---|---|---|
| 0 | u32 | 0 |
| 4 | u32 | packed size: the data bytes at offset 36 |
| 8 | u32 | unpacked size |
| 12 | u16 | method: low byte 0 = stored, 1 = imploded; high byte flags 0x02 = 8 KiB window, 0x04 = literal tree (seen: 0x0000, 0x0001, 0x0601) |
| 14 | u16 | 0x14 in every entry |
| 16 | u16 | 0x1449 in every entry |
| 18 | 13 bytes | 8.3 file name, NUL-terminated (the rest of the field is left-over bytes) |
| 31 | 5 bytes | not needed (attribute and DOS time/date of the file, *hypothesis*) |
| 36 | packed size | the data |
| | 16 bytes | trailer up to the next entry, not needed (it repeats the start of a ZIP local header: the archiver was built on PKZIP code, *hypothesis*) |

## Implode *(verified)*

The data of an imploded entry is a PKZIP 1.x "implode" stream (PKZIP method 6, `UNPAK.EXE` calls it
`_UnExplodeAsm`):

1. Shannon-Fano trees, each as a count byte `k` and `k + 1` bytes; every byte gives `(b >> 4) + 1` symbols of bit
   length `(b & 15) + 1`, symbols in increasing order. With the literal tree (flag 0x04) first 256 literal lengths,
   then always 64 length codes and 64 distance codes.
2. The codes are canonical (shorter codes first, equal lengths by symbol); the stream holds every code bit inverted,
   most significant bit first. Plain bits are read least significant bit first.
3. Then until the unpacked size is reached: bit 1 = a literal (a code of the literal tree, or 8 plain bits without
   it); bit 0 = a match: 6 (4 KiB window) or 7 (8 KiB) low distance bits, the distance code as high bits, distance =
   value + 1; the length code, 63 adds 8 plain bits; length + 2 (+ 3 with the literal tree). A distance before the
   start of the output copies zeros.

OpenA4: `formats::Pak`, `formats::explode` (`src/formats/src/pak.cpp`); `content` reads a set of installer disks
(images or a folder with one sub folder per disk) as the installed game (`src/content/src/pak_install.cpp`), so
identification and import treat it like an installed copy. Manifests list the unpacked files plus the installer's own
files (kind `extra`); the archives themselves are not listed.
