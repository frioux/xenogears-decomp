# Code on disc 1 beyond the first eleven binaries

Disc 1 holds **14 distinct code files** besides the eleven binaries the project started from: 8
overlays and 6 small effect overlays that share one address, together **152,580 bytes of code in
415 functions**. All are built and matched: each function is C or assembly source.
Of `movie_player`'s 53 functions 44 (9,320 bytes) are Psy-Q library code or its data words.

Disc 2 has no code that disc 1 lacks; see [Disc 2](#disc-2).

## The files

*dir/file* is what `overlays.yaml` calls `directory_id`/`file_id`: the index into the header
table (`ArchiveSetIndex(a, b)` is directory `a + b`) and the 1-based file in it. *abs* is the
0-based index in the archive table. All are stored uncompressed.

| name | dir/file | abs | load address | file bytes | code bytes | functions | what it is |
|---|---|---|---|---|---|---|---|
| `battle_end` | 0x10/0x4 | 2596 | 0x801DE000 | 25,856 | 25,720 | 61 | end of a battle: results, experience, level-up |
| `name_entry` | 0x10/0x8 | 2600 | 0x801C5000 | 28,980 | 28,256 | 68 | menu overlay 3, the character and gear name entry screen |
| `battle_start` | 0xC/0x4 | 2615 | 0x801E4000 | 22,208 | 21,876 | 51 | battle scene set-up and opening transitions |
| `battle_event` | 0x20/0x1 | 3087 | 0x801E5000 | 19,516 | 18,940 | 105 | optional in-battle overlay (`g_BattleOverlayEnabled`) |
| `movie_player` | 0x18/0x1 | 19 | 0x801D3000 | 88,604 | 14,320 | 53 | stream player plus MDEC/CD streaming library |
| `battle_effect_0` | 0xE/0x2 | 3381 | 0x801FC000 | 1,832 | 1,784 | 4 | effect overlay, id 0 and default |
| `battle_effect_2` | 0xE/0x4 | 3383 | 0x801FC000 | 1,508 | 1,508 | 3 | effect overlay, id 2 |
| `battle_effect_3` | 0xE/0x5 | 3384 | 0x801FC000 | 3,612 | 3,488 | 4 | effect overlay, id 3 |
| `battle_effect_4` | 0xE/0x6 | 3385 | 0x801FC000 | 2,068 | 2,068 | 5 | effect overlay, id 4 |
| `battle_effect_5` | 0xE/0x7 | 3386 | 0x801FC000 | 1,924 | 1,924 | 5 | effect overlay, id 5 |
| `battle_effect_6` | 0xE/0x8 | 3387 | 0x801FC000 | 3,660 | 3,604 | 8 | effect overlay, id 6 |
| `field_debug` | 0x4/0xAD | 595 | 0x80280000 | 25,032 | 18,304 | 29 | field debug library (debug only) |
| `battle_debug` | 0x12/0x6 | 2611 | 0x80280000 | 8,432 | 7,688 | 16 | battle debug pages (debug only) |
| `battle_select` | 0x12/0x1 | 2606 | 0x801E0000 | 7,644 | 3,100 | 3 | encounter and party picker |

## Evidence

"Lands" means the `jal` target is the first instruction after a `jr ra`, its delay slot and
any padding, at the given load address. Internal calls are the file's own `jal`s into itself.

| overlay | load site | callers that land | internal calls that land |
|---|---|---|---|
| `battle_end` | `BattleRunScene`, `battle/main/misc1.c:301`, literal address | battle: 0x801DE594, 0x801DF270, 0x801DF4C0, 0x801E252C | `XenoBattle` |
| `name_entry` | `system/menu.c:249`, file `g_MenuOverlayIndex + 5` | main exe: `NameEntryMain` (menu index 3) | `XenoMenu260` |
| `battle_start` | `SoundLoadAndPlaySedsBank`, `system/temp3_b.c`, stream queue entry 2 | battle: 0x801E5840, 62E0, 7210, 8588, 893C, 91E8, 9594 | `XenoBattle` (`misc1`, `misc3`), `XenoBattleTail` (`misc2`, `misc4`, `misc5`) |
| `battle_event` | `BattleLoadOverlay`, `battle/main/misc1.c:95`, literal address | battle: 0x801E5160, 0x801E563C, 0x801E879C | `XenoBattle` (`misc1`-`misc3`), `XenoBattleTail` (`misc4`) |
| `movie_player` | `MovieMain` (`movie/main/main.c:88`) and `FieldRunStreamedSequence` (`field/main/misc5.c:1187`, file 0xA9), into a heap block | movie: 0x801D3538, 37CC, 3F7C, 4318, 43B0; field: the same but 4318 | `XenoMovie` (`main/`); `PSY-Q` and `PSY-Q-Stream` for the library code |
| `battle_effect_N` | `BattleReloadStageFile`, `battle/main/misc33.c:381`, file `id + 2` | one battle function per id, see below | 10 of 10 |
| `field_debug` | `field/main/main.c:247`, only when `g_FieldSystemMode == SYSTEM_MODE_PC_HDD` | field: all ten `func_8028xxxx` | `XenoField` |
| `battle_debug` | `battle/main/misc1.c:181`, only when `g_DebuggerState[0] != -1` | battle: 0x8028022C, 0x80280A9C | `XenoBattle` (`misc1`), `XenoBattleTail` (`misc2`) |
| `battle_select` | `battle/main/misc1.c:167`, only when `g_GameEncounterLoadPending != 0` | battle: 0x801E0A34 | `XenoBattle` |

All `jal`s from the battle overlays into `battle.bin` land too: 19 of 19 (`battle_end`),
22 of 22 (`battle_start`), 41 of 41 (`battle_event`), 4 of 4, 1 of 1 and 3 of 3.
`field_debug` lands 9 of 9 in `field.bin`.

What each one is comes from these facts:

- `battle_end` calls `GetWeaponName`, `GetItemName`, `GetGearAccessoryName`,
  `BattleParseNumberToDigits`, `GamePartyReloadSkinsFromFieldArchive`.
- `name_entry` draws a glyph grid and writes the edited name into `g_GameState.strings`. Its string
  `BISLPS-00800` (a memory card file name) is also in `shop_menu`, which shares most of the window code.
- `battle_start` is entered by `SoundLoadAndPlaySedsBank`'s callers in `misc29_b.c`, which choose
  between four of its functions as transitions; it creates actors and loads the stage. Its
  address range overlaps `battle_event`, so the two are never resident together.
- `battle_event` uses `g_BattlePrimPool` 249 times, plays sprite animations, moves the camera,
  shows text, and writes `g_BattleDiscChangePending` and `g_MovieRequestSection`. "Scripted
  battle event" is an inference from that; `g_BattleOverlayEnabled` is what turns it on.
- `movie_player` has the libpress strings (`MDEC_rest:bad option`, `MDEC_in_sync`). Code is
  0x801D30C4 to 0x801D68B4 (`g_MovieFieldStepMode`); the rest is data, mostly decoder tables.
- `battle_debug` and `field_debug` are nearly all `FontPrintf` calls on named debug pages.

The start of three of them, at the load address given:

```
battle_event 801e5160  addiu sp,sp,-0x48 / sw ra,0x40(sp) / sw s3,0x3C(sp) / sw s2,0x38(sp)
battle_debug 8028022c  addiu sp,sp,-0x28 / lui v1,0x8006 / lbu v1,-0x6A64(v1) / ori v0,zero,2 / sw ra,0x24(sp)
battle_effect_0 801fc064  addiu sp,sp,-0x78 / sw ra,0x74(sp) / sw fp,0x70(sp) / sw s7,0x6C(sp)
```

## Variants and copies

Directory 0xE files 2 to 33 are 32 effect overlays, but only six differ. Files 2, 3 and 9 to
33 are 27 identical copies of `battle_effect_0`. The id is a 6-bit field of the sprite
animation header (`SpriteSetupAnimPackage` puts it in `g_BattleRequestedStageFileId`).

| id | entered from battle at | target |
|---|---|---|
| 2 | 0x800B6BE4 | 0x801FC53C |
| 3 | 0x800B6B4C | 0x801FC4C4 |
| 4 | 0x800B4CE0 | 0x801FC7B0 |
| 5 | 0x800B4CF4 | 0x801FC6FC |
| 6 | 0x800B4270 | 0x801FC898 |

No reference to a function of `battle_effect_0` was found in any image, so it may be dead code.

The rest of the disc's code is copies: `menu.bin` is stored five times (abs 39, 2597, 2599,
2603, 3957), `lib_gear.bin` three times (2143, 2604, 3960), `movie_player` twice (19, 591).

## Compiler

Two marks can be read from the bytes. A small constant is loaded with `ori` in most presets
and with `addiu` in the ones that pass `--dont-expand-li` (`XenoWorldMap`, `XenoBattleTail`)
and in parts of the main exe. Division has `break` checks only under `--expand-div`. None of the fourteen uses
`gp`. gcc 2.6.3 and 2.7.2 were not told apart by these marks; `try_flags.sh` has to do that.

| overlay | marks | functions identical to known ones (immediates masked) | preset (`gears.toml`) |
|---|---|---|---|
| `battle_end` | `ori`, bare `div` | `MenuSetStatBarQuadColors`, `MenuSetStatBarValues`, both 2.6.3 | `XenoBattle` |
| `name_entry` | `ori` | 54 of 68 (17,648 of 28,256 bytes), from `menu`, `shop_menu`, `member_change_menu`, all 2.6.3 | `XenoMenu260` |
| `battle_start` | runs: `ori` to 0x801E62E0, `addiu` to 0x801E70E8, `ori` to 0x801E7F4C, `addiu` to the end | `BattleDrawShatterTask`, `BattleDrawSyncAndFree`, `WorkListsDeleteTasks`, all cdk | `XenoBattle` (`misc1`, `misc3`), `XenoBattleTail` (`misc2`, `misc4`, `misc5`) |
| `battle_event` | `ori`, then `addiu` from 0x801E9430 | none | `XenoBattle` (`misc1`-`misc3`), `XenoBattleTail` (`misc4`) |
| `battle_effect_*` | `addiu`, bare `div` | id 6 shares three with cdk units and a 740-byte one with `battle_start` | `XenoBattleTail` |
| `movie_player` | `ori` to 0x801D444C, then `addiu` | none | `XenoMovie` (`main/`); `PSY-Q` and `PSY-Q-Stream` for the library code |
| `field_debug` | `ori` | `ModelLoadImageList` | `XenoField` |
| `battle_debug` | `ori`, then `addiu` from 0x80280844 | none | `XenoBattle` (`misc1`), `XenoBattleTail` (`misc2`) |
| `battle_select` | `ori` | none | `XenoBattle` |

In `movie_player`, `DecDCTvlcSize` (0x801D4C98) and `DecDCTvlcSize2` (0x801D5030) are hand-written: each keeps a word in the text
section just before itself and reaches it through `t0`. No other file showed such code, but
only the prologues were looked at, not every function.

## How they are wired

All fourteen are built, checked by `make check` and counted in the progress report. `AGENTS.md` section 9 describes how host symbols are shared.

| binary | units (file offset) | symbol tables it loads besides its own and the main exe's |
|---|---|---|
| `battle_end` | `main/misc1` (0x48), `misc2` (0x1710), `misc3` (0x2A4C), `misc4` (0x4794) | `battle` |
| `name_entry` | `main/window` (0x40), `main/save` (0x4FC0) | |
| `battle_start` | `main/misc1` (0x48), `misc2` (0x22E0), `misc3` (0x30E8), `misc4` (0x3F4C), `misc5` (0x4964) | `battle` |
| `battle_event` | `main/misc1` (0x160), `misc2` (0x1750), `misc3` (0x2E14), `misc4` (0x43E8) | `battle` |
| `battle_effect_N` | `main/main` | `battle` |
| `movie_player` | `main/main` (0xC4), then `psyq/`: `libpress/libpress` (0x144C), `libpress/vlc` (0x1C98), `libpress/vlc2` (0x2030), `libspu/EncSPU` (0x23C0), `libcd/stream` (0x283C) | |
| `battle_select` | `main/main` (0x124) | `battle` |
| `field_debug` | `main/main` (0x11EC) | `field` |
| `battle_debug` | `main/misc1` (0x22C), `misc2` (0x844) | `battle` |

Which cuts are original object boundaries:

- `battle_start`, all four: the `li` spelling changes at the first three, and the jump tables at
  0x20 and 0x34 cannot be in one object (cc1 aligns each to 8 within its object).
- `battle_event` 0x43E8 and `battle_debug` 0x844: the `li` spelling changes there.
- `battle_end`: one boundary lies between 0x29F4 and 0x4794, because `.data` and `.bss` each hold
  the early globals before the late ones. The other cuts are for convenience.
- `name_entry` 0x4FC0 and the other two in `battle_event` are for convenience: move them if a
  unit's strings or tables will not fall into place.

Every unit owns its jump tables, so a C `switch` links. Psy-Q functions whose behaviour is that of
a function the SDK headers declare have their SDK names; the rest are still `func_`.

`extract_overlays.py` writes whole sectors for an uncompressed file, so a `disc/` file is larger
than the archive entry; the padding is all zero.

## How the scan worked, and what it can miss

Every archive entry was read and searched for `jr ra` at every byte offset, raw, and again
after trying LZSS decompression at every byte offset, and once more inside each result. The
sectors that no archive entry owns were searched too: 191 sectors, 32 of them not empty, no
hits. The ISO file system lists only `SLUS_006.64` and `SYSTEM.CNF`.

- The scan finds the eleven binaries known before it.
- Measured the same way, code size and function count equal `progress.json` exactly for nine
  of the eleven. The main exe differs by +308 bytes and `battling` by -520.
- Five other files had one stray hit each (abs 93, 732, 1515, 1527, 3039). None has a stack
  adjustment within 128 bytes of it, and 20 to 40% of the words around it are not instructions.
- The movie region (sectors 41 to 108560) was swept sector by sector. Of 21 hits, 16 are at
  byte 6 of a stream sector, where the header says "8 chunks, frame 0x3E0", which reads as
  `jr ra`; the rest are single hits inside compressed frames.
- Code compressed by something other than LZSS, or with no `jr ra` in it, would be missed.

## Disc 2

**No executable code on disc 2 differs from disc 1, and it has no code file that disc 1 lacks.**

- 24 of the 25 binaries, extracted with `tools/scripts/overlays.yaml` (same dir/file ids), have
  the sha1 in `config/checksum.sha`.
- The main executable is `SLUS_006.69`, 303,104 bytes like `SLUS_006.64`. 18,576 bytes differ, all
  in data: 18,549 in `g_BuiltinArchiveTable` (0x80010004, the built-in copy of the file table) and
  27 in `g_BuiltinArchiveHeader` (0x80018004, directory offsets and disc number). No function differs.
- Matching disc 2's executable would need only that data. `make extract` does not take a disc 2
  image as is: `extract_exe.py` looks for `SLUS_006.64`.

File table: 4,146 as the last entry against 4,151; directory starts are 5 lower from the point
where the movie directory (0x19) is 5 entries shorter. Hashing each entry at its declared size,
14 disc 2 entries have content found nowhere in disc 1's table: the 12 movie entries, the
executable and `SYSTEM.CNF`. Every other entry is a byte-for-byte copy of some disc 1 entry.

Directory 4 has 1,175 files on both discs, but on disc 2 868 of them are the same 24-byte
`CDMAKE Dummy` stub (31.6 MB in the directory against 169.2 MB). `field_debug` (file 0xAD) is
present and identical.

Every disc 2 sector whose user data occurs in no disc 1 sector (169,648) was searched for
`jr ra`: 169,612 are movie sectors, 19 are outside every entry (no hits) and 17 belong to the
executable and `SYSTEM.CNF` (no hits). The movies have 26 hits: 24 are the stream header at
byte 6, and 2 are single words inside compressed frames. The movie entries were not tried as
compressed data.
