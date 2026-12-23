# Code on disc 1 outside the eleven binaries

Disc 1 holds **14 distinct code files that the project does not build**: 8 overlays and 6
small effect overlays that share one address. Together they are **152,580 bytes of code in
415 functions**. Counting them moves the completion figure from 98.15% to **88.98%**.

| | code bytes | functions | matched code | matched functions |
|---|---|---|---|---|
| eleven binaries (`reports/progress.json`) | 1,480,468 | 4,599 | 1,453,116 = 98.15% | 4,395 = 95.56% |
| unaccounted | 152,580 | 415 | 0 | 0 |
| all | 1,633,048 | 5,014 | **88.98%** | **87.65%** |
| all but the three debug overlays | 1,603,956 | 4,966 | 90.60% | 88.50% |

Disc 2 was not examined.

## The files

*dir/file* is what `overlays.yaml` calls `directory_id`/`file_id`: the index into the header
table (`ArchiveSetIndex(a, b)` is directory `a + b`) and the 1-based file in it. *abs* is the
0-based index in the archive table. All are stored uncompressed.

| proposed name | dir/file | abs | load address | file bytes | code bytes | functions | what it is |
|---|---|---|---|---|---|---|---|
| `battle_end` | 0x10/0x4 | 2596 | 0x801DE000 | 25,856 | 25,720 | 61 | end of a battle: results, experience, level-up |
| `save_menu` | 0x10/0x8 | 2600 | 0x801C5000 | 28,980 | 28,256 | 68 | menu overlay 3, memory card save/load |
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
| `battle_end` | `BattleRunScene`, `battle/main/misc1.c:301`, literal address | battle: 0x801DE594, 0x801DF270, 0x801DF4C0, 0x801E252C | 59 of 59 |
| `save_menu` | `system/menu.c:249`, file `g_MenuOverlayIndex + 5` | main exe: `func_801CBDBC` (menu index 3) | 67 of 67 |
| `battle_start` | `SoundLoadAndPlaySedsBank`, `system/temp3_b.c`, stream queue entry 2 | battle: 0x801E5840, 62E0, 7210, 8588, 893C, 91E8, 9594 | 38 of 38 |
| `battle_event` | `BattleLoadOverlay`, `battle/main/misc1.c:95`, literal address | battle: 0x801E5160, 0x801E563C, 0x801E879C | 100 of 100 |
| `movie_player` | `MovieMain` (`movie/main/main.c:88`) and `FieldRunStreamedSequence` (`field/main/misc5.c:1187`, file 0xA9), into a heap block | movie: 0x801D3538, 37CC, 3F7C, 4318, 43B0; field: the same but 4318 | 32 of 33 |
| `battle_effect_N` | `BattleReloadStageFile`, `battle/main/misc33.c:381`, file `id + 2` | one battle function per id, see below | 10 of 10 |
| `field_debug` | `field/main/main.c:247`, only when `g_FieldSystemMode == SYSTEM_MODE_PC_HDD` | field: all ten `func_8028xxxx` | 13 of 13 |
| `battle_debug` | `battle/main/misc1.c:181`, only when `g_DebuggerState[0] != -1` | battle: 0x8028022C, 0x80280A9C | 10 of 10 |
| `battle_select` | `battle/main/misc1.c:167`, only when `g_GameEncounterLoadPending != 0` | battle: 0x801E0A34 | 2 of 2 |

All `jal`s from the battle overlays into `battle.bin` land too: 19 of 19 (`battle_end`),
22 of 22 (`battle_start`), 41 of 41 (`battle_event`), 4 of 4, 1 of 1 and 3 of 3.
`field_debug` lands 9 of 9 in `field.bin`.

What each one is comes from these facts:

- `battle_end` calls `GetWeaponName`, `GetItemName`, `GetGearAccessoryName`,
  `BattleParseNumberToDigits`, `GamePartyReloadSkinsFromFieldArchive`.
- `save_menu` has the string `BISLPS-00800` (a memory card file name) and uses `g_Menu` 365 times.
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

| overlay | marks | functions identical to known ones (immediates masked) | start with |
|---|---|---|---|
| `battle_end` | `ori`, bare `div` | `MenuSetStatBarQuadColors`, `MenuSetStatBarValues`, both 2.6.3 | `XenoBattle` |
| `save_menu` | `ori` | 54 of 68 (17,648 of 28,256 bytes), from `menu`, `shop_menu`, `member_change_menu`, all 2.6.3 | `XenoMenu260` |
| `battle_start` | runs: `ori` to 0x801E62E0, `addiu` to 0x801E70E8, `ori` to 0x801E7F4C, `addiu` to the end | `BattleDrawShatterTask`, `BattleDrawSyncAndFree`, `WorkListsDeleteTasks`, all cdk | `XenoBattle` and `XenoBattleTail`, four units at least |
| `battle_event` | `ori`, then `addiu` from 0x801E9430 | none | `XenoBattle`, tail `XenoBattleTail` |
| `battle_effect_*` | `addiu`, bare `div` | id 6 shares three with cdk units and a 740-byte one with `battle_start` | `XenoBattleTail` |
| `movie_player` | `ori` to 0x801D444C, then `addiu` | none | `XenoMovie` for the first 5,000 bytes; the other 9,320 look like Psy-Q code |
| `field_debug` | `ori` | `ModelLoadImageList` | `XenoField` |
| `battle_debug` | `ori`, then `addiu` from 0x80280844 | none | `XenoBattle`, then `XenoBattleTail` |
| `battle_select` | `ori` | none | `XenoBattle` |

In `movie_player`, 0x801D4C98 and 0x801D5050 are hand-written: each keeps a word in the text
section just before itself and reaches it through `t0`. No other file showed such code, but
only the prologues were looked at, not every function.

## Adding one

`extract_overlays.py` writes whole sectors for an uncompressed file, so the `disc/` file is
larger than the archive entry; the padding is all zero. Use these for the yaml:

| name | size in `disc/` | sha1 of that file | first code offset | end of code |
|---|---|---|---|---|
| `battle_end` | 0x6800 | `8dbd617ee8bc09cfac1659535ca5ec912f13a76d` | 0x48 | 0x64C0 |
| `save_menu` | 0x7800 | `04ddcfcf185ef46d116290c90c4ecdf58b0ed184` | 0x40 | 0x6EA0 |
| `battle_start` | 0x5800 | `513ba47ad3d255d72ebe9fdad6b010c9767257ea` | 0x48 | 0x55BC |
| `battle_event` | 0x5000 | `05aac37f115291ec0574ef2bf21420d4752ac6a9` | 0x160 | 0x4B5C |
| `movie_player` | 0x16000 | `ca808fed8ab02a7bd41d297da4bc51b0c0108028` | 0xC4 | 0x38B4 |
| `battle_effect_0` | 0x800 | `76999b15a653f63bbc92aa573b679954534ef5cc` | 0x0 | 0x6F8 |
| `battle_effect_2` | 0x800 | `8f204ef7dc07e536488faf8f19b4b6f39e1a6636` | 0x0 | 0x5E4 |
| `battle_effect_3` | 0x1000 | `5aff3f173800cc5115d13b5b2009f54b60bbea2d` | 0x74 | 0xE14 |
| `battle_effect_4` | 0x1000 | `395e8801bd54e391b001ef52257703302ce920cc` | 0x0 | 0x814 |
| `battle_effect_5` | 0x800 | `9cc3ef7cb32d3c20b91a0bc2e0ed8032813c1bbe` | 0x0 | 0x784 |
| `battle_effect_6` | 0x1000 | `01aa8b0d2a779ec9332e4f8101eab7b9782496f2` | 0x0 | 0xE14 |
| `field_debug` | 0x6800 | `e7d079f79fa567062954ac4051758e497c833304` | 0x11EC | 0x596C |
| `battle_debug` | 0x2800 | `e9bba29c499d3ab2fbf5801ca89065c04ad290c5` | 0x22C | 0x2034 |
| `battle_select` | 0x2000 | `cb7dc4e7486e88b25f8e6ba31a1df1362a85f92a` | 0x124 | 0xD40 |

1. `tools/scripts/overlays.yaml`: `directory_id` and `file_id` from the first table, no
   `compressed`. Several are there already as commented `dir_0x10_file_...` lines.
2. `config/<name>.yaml` by the recipe in `AGENTS.md` section 9. A battle overlay also needs
   `config/symbol_addrs.battle.txt` in `symbol_addrs_path`, and `field_debug` needs field's:
   they call into the host overlay. No current config lists another overlay's symbols
   (`battle`, `movie` and `member_change_menu` were looked at), so this is untried.
3. `gears.toml`, `tools/objdiff/config.yaml`, `config/checksum.sha`, `check_bin.sh`,
   `select_target.py`, as for any overlay.
4. Headers: `include/battle/` for the battle ones, the menu headers and `system/menu.h` for
   `save_menu`, `include/movie/player.h` for `movie_player`, `include/system/debug.h` for
   `field_debug`.

Suggested order:

1. `battle_end`: always loaded, one assembler style, holds the experience code other lanes cite.
2. `save_menu`: 62% of its bytes have a decompiled twin in another menu.
3. `battle_start`: runs in every battle; needs its unit split settled first.
4. `battle_event`: 105 small functions.
5. `battle_effect_*`: 14,376 bytes, but six binaries' worth of configuration.
6. `movie_player`: 5,000 bytes of game code; the library half is a version hunt.
7. `field_debug`, `battle_debug`, `battle_select`: not reached in normal play as far as the C shows.

## Comments in the tree this contradicts

- `include/system/debug.h` says the debug library "is not part of the retail image". It is on
  the disc, as `field_debug`.
- `BattleReloadStageFile` (`battle/main/misc33.c`) says it reloads a "backdrop sprite sheet".
  The files are code, which is why it calls `FlushCache`.

## How the scan worked, and what it can miss

Every archive entry was read and searched for `jr ra` at every byte offset, raw, and again
after trying LZSS decompression at every byte offset, and once more inside each result. The
sectors that no archive entry owns were searched too: 191 sectors, 32 of them not empty, no
hits. The ISO file system lists only `SLUS_006.64` and `SYSTEM.CNF`.

- The scan finds all eleven known binaries.
- Measured the same way, code size and function count equal `progress.json` exactly for nine
  of the eleven. The main exe differs by +308 bytes and `battling` by -520.
- Five other files had one stray hit each (abs 93, 732, 1515, 1527, 3039). None has a stack
  adjustment within 128 bytes of it, and 20 to 40% of the words around it are not instructions.
- The movie region (sectors 41 to 108560) was swept sector by sector. Of 21 hits, 16 are at
  byte 6 of a stream sector, where the header says "8 chunks, frame 0x3E0", which reads as
  `jr ra`; the rest are single hits inside compressed frames.
- Code compressed by something other than LZSS, or with no `jr ra` in it, would be missed.
