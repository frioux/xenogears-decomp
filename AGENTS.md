# AGENTS.md — working on the Xenogears decompilation

This is the runbook for anyone, human or agent, making progress on this repo. It
assumes you will use LLM agents heavily and tells you how to do that well. Read it
once, then follow the loop in **Contribution loop**.

The goal is a **matching** decompilation of Xenogears (US, `SLUS_006.64`) and its
overlays: C that the original compilers turn into byte-identical output. Progress
is measured by `objdiff` and published at <https://frioux.github.io/xenogears-decomp/>.
Matching is complete: every function is C or, where the original was assembly too,
assembly source. The open work is in section 8.

## 1. What is in the repo

| Path | Purpose |
|---|---|
| `config/*.yaml` | splat configs, one per binary: where each C unit sits in the binary |
| `config/symbol_addrs.<bin>.txt` | symbol names and addresses, one file per binary |
| `config/overlay_entries.<bin>.txt` | functions `<bin>` calls in the overlays it loads (`battle`, `field`, `movie`, `slus_006.64`); see section 9 |
| `src/<bin>/...` | C source, one directory per binary. A `.s` file here is the source of a function that was assembly in the original too (`ASM_SOURCE`, section 4) |
| `include/` | headers. `common.h` is included first by every unit |
| `asm/` (generated) | splat output: the disassembly `expected/` is built from, the listing behind each `INCLUDE_ASM` stub (`asm/<bin>/nonmatchings/<unit>/<Func>.s`), and the data segments not yet in C. Nothing in it is source |
| `expected/` (generated) | the original code assembled to `.o` files, for diffing |
| `build/` (generated) | compiler output, `build/out/*` final binaries, `build/progress.json` report |
| `gears.toml` | compiler and flag presets per source path. Read this before touching a unit |
| `tools/gears` | Rust metabuild tool that runs splat and writes `build.ninja` |
| `tools/gcc-*-psx`, `tools/maspsx` | the period compilers (Linux i386 binaries) and the assembler shim |
| `tools/scripts/` | extraction, diffing, naming, build-mode and disc scripts (section 2) |
| `tools/progress/` | progress site renderer and publisher |
| `disc/` (gitignored) | `SLUS_006.64` and overlay `.bin` files extracted from the disc. Never commit these |

Binaries built and checked, 25 in all (`config/checksum.sha` is the list the tools read):
`slus_006.64`, `field`, `battling`, `world_map`, `battle`, `menu`, `movie`,
`member_change_menu`, `shop_menu`, `gear_shop_menu`, `lib_gear`, `battle_end`, `name_entry`,
`battle_start`, `battle_event`, `battle_effect_0` and `_2` to `_6`, `movie_player`,
`battle_select`, `field_debug`, `battle_debug`. `reports/overlays.md` says what each one is, where it is on the disc and who
calls it.

## 2. Environment

The compilers are Linux x86 binaries, so the build runs natively only on
linux/x86_64. Everywhere else `make` transparently runs the build inside the
`ethos:latest` Docker image (built from `./Dockerfile`).

**macOS (this machine):** Docker is provided by colima with Rosetta enabled.
Under plain qemu emulation the assembler segfaults intermittently; Rosetta is
required for a reliable build.

```sh
colima status || colima start --vz-rosetta   # once per boot
make check                                   # ~1 min: clean build + sha256 of all outputs
make check CACHE=1                           # ~25 s: the same, compiles from the shared cache
```

**Inputs.** Extract the game binaries from a disc 1 image (raw `MODE2/2352` `.bin`):

```sh
make extract DISC="/path/to/Xenogears (USA) (Disc 1).bin"   # writes disc/SLUS_006.64 + overlays, verifies sha1
python3 tools/scripts/verify_disc.py                          # re-check any time
```

A host Python venv (`.venv`, Python 3.13) with `requirements.txt` installed exists
for running splat and the scripts on the host; the container has its own.

**Make targets**

| Target | What it does |
|---|---|
| `make help` | list the targets |
| `make check` | clean, build in *matching* mode, verify every output's sha256, that each binary fits its memory (`config/memory_map.txt`), `not_c.tsv` and the source lint. The gate before any commit |
| `make shiftable` / `shiftable-check` / `shift-test` | the relocatable build and its checks (Modifiable builds, below) |
| `make disc` | write a disc image holding `build/out` (below) |
| `make lint` / `make test` | the checks that need no disc: repository lint, and the maspsx and gears tests. CI runs both |
| `make placeholders` / `make probes` | rewrite `reports/placeholders.tsv` / `reports/probes.tsv` |
| `make boot-test` | write a disc image from the shiftable build and boot it in PCSX-Redux (on the host; `PAD=slus_006.64=0x1000` pads it first) |
| `make build` | same without the checksum |
| `make check CACHE=1` (also `build`, `shiftable-check`, `shift-test`) | the same clean build and checks, with cc1, maspsx and as outputs taken from the cache under `~/xw/cache/build` when the same command ran on the same input before (`tools/scripts/fastbuild.py`, whose docstring says what the key holds). `objdiff-config`, `parks` and `check_bin.sh` use it by default (`CACHE=0` to not); `check` does not |
| `make objdiff-config` | clean, build in *report* mode, assemble originals into `expected/`, write `objdiff.json`. Prerequisite for `diff_func.sh` |
| `make report` | `check`, `objdiff-config`, `build/progress.json`, then `tools/progress/verified.py`: every live C function counts as matched, whatever objdiff scores its relocations |
| `make parks` | `objdiff-config`, then compile every parked body and score it into `reports/parks.tsv` (section 3, Parks). Exit status 1 if a body does not compile |
| `make progress` | `report` + render `build/progress-site/index.html` |
| `make progress-publish` | `report` + render with history + push to `gh-pages` |
| `tools/rounds/clone.sh` | the clone pool for parallel lanes (`new`/`reset`/`merge`/`clean`), see section 7; `tools/rounds/sync-report.sh` copies report mode into reset clones |
| `tools/scripts/not_c.py` | regenerate `config/not_c.tsv`, the functions that are not C (hand-written or SDK assembly, padding, data), by instruction evidence; splat's `Handwritten function` comment is not evidence (every GTE function has it). The progress site reports a second "decompilable" figure without them. `make check` fails if the file is stale. |
| `tools/scripts/probes.py` | list the live functions that hold a compiler-steering probe (section 6) that can be told mechanically (empty, nested, single-assignment or bare multi-statement `do { } while (0)`, pointer parameters copied to a local of the same type, identical `if`/`else` arms, `volatile` casts and declarations, `-(-x)`) in `reports/probes.tsv`; `--check` fails if the file is stale. Dead stores still need a reader. |
| `tools/scripts/rename_sym.py --bin <bin> Old=New ...` | rename functions and `D_` data of one binary (`-f names.txt` for a batch, `-n` for a dry run): its symbol table, its sources, the headers only it includes and the binaries that refer to its symbol; a main-exe symbol is renamed everywhere. Adds the `symbol_addrs` entry when there is none, and writes nothing if any pair has a problem (name taken, ambiguous shared header, stub). |
| `tools/scripts/placeholders.py` | count the placeholder names per binary (`func_`, default locals, and `D_` globals that some code reads, those only ever written, those no C refers to beyond declaring them) and per declaring directory (`unk` fields split the same way, `Unk` types; needs `clang`) into `reports/placeholders.tsv`; `--check` fails if the file is stale. |
| `tools/scripts/declcheck.py` | check that the units agree on one set of declarations, as a modern compiler sees them: global types, prototypes, undeclared calls, `extern`s in .c files, clang errors and warnings, per binary, into `build/declcheck.tsv` (needs libclang, `LIBCLANG` overrides; no Docker). A report, not part of `make lint`: the counts should only go down. |
| `tools/scripts/lint_sources.py` | scan `src/` for source mistakes that only surface as a confusing link error (a function both `INCLUDE_ASM`'d and defined in C, an unclosed block comment, ...), for inline assembly in `.c` files, and for assembly source out of step with its `ASM_SOURCE` lines or with `config/not_c.tsv`. `make check` runs it. |
| `tools/scripts/check_bin.sh <bin>` | rebuild in matching mode (through the compile cache) and byte-check one output (~35 s). Use it when objdiff refuses to reach 100% for a function whose only difference is a relocation the linker resolves identically (a section-relative `.rodata` jump table against a named `jtbl_`). Leaves the tree in matching mode. |
| `tools/scripts/permute.sh <unit> <Func> [--minutes N] [-j N]` | run [decomp-permuter](https://github.com/simonlindholm/decomp-permuter) on one function, parked or live: thousands of small random edits to the C, each compiled with the unit's compiler and scored against the original (0 = identical). For a body that is structurally right and a register or delay slot off. Prints `RESULT PERMUTER_ZERO\|BETTER\|NONE` and the best candidate's diff; port the change by hand and confirm with `diff_func.sh`. Fetches the permuter into `tools/decomp-permuter` (gitignored) on first use; needs report mode. `--minutes 0` only scores the body. On an arm64 host it runs native builds of the same `cc1`s (`tools/permuter-native/`, image built on first use) at about 7x the Rosetta speed on a 670-instruction function and 10-20x on smaller ones (roughly 70-250 candidates a second), so a 10-minute run is 40,000 to 150,000. `-j` defaults to every VM core; pass a smaller one when sharing the machine. |
| `tools/scripts/cc1_equiv.py` | prove the permuter's native compilers emit byte for byte what `tools/gcc-*` emit, over every unit, parked body and a sample of mutated candidates. Run after changing `tools/permuter-native/`, a preset or a compiler. |
| `tools/scripts/own_rodata.py <bin>/<unit>` | give an overlay unit its own switch jump tables so a C `switch` links (section "Switch jump tables in overlays"). |
| `tools/scripts/ghidra_info.py <Func\|addr>` | whole-program facts from a headless Ghidra pass: inferred prototype, callers across all the binaries with the constants they pass, callees, globals, strings, and the struct offsets reached through each parameter or global. `--struct <global>` / `--struct-of <Func> paramN` aggregate offsets over every function touching that base; `--c` appends Ghidra's C (reading aid only). Reads `~/xw/ghidra-out` (`GHIDRA_OUT`), keyed by address, and re-resolves names from the current `symbol_addrs`, so it survives renames. |
| `tools/ghidra/run.sh [bin ...]` | regenerate that database (a few minutes for all of them; needs Ghidra, `brew install ghidra`, and `build/out/*.elf` from a matching build). Only needed after a splat boundary change or a new overlay, not after renames. |
| `tools/scripts/variants.py <unit> <Func> <dir-or-file>` | score many candidate bodies of one function (live or parked) against retail in one compiler run, with the unit's preset (or `--cc`/`--g`): one `*.c` file per variant, or one file with `//== name` markers. Compares as `diff_func.sh` does; exact matches first. Needs report mode; 900 variants of a small function take about 5 s. |
| `tools/scripts/cc1_probe.sh <unit> <snippet.c> [--gcc NAME] [--opt -O2] [--gp -G0]` | compile a self-contained snippet with one unit's real cc1 and flags (parsed out of `build.ninja`, so it needs report mode) and print the assembly, then one `PROBE <sym> high=<reg> low=<reg>` line per symbol address the snippet takes. Answers "which register does this spelling put the `%hi` in?" in ~10 s without editing the unit; `tools/scripts/probe_example.c` is a worked example. |
| `make shell` | bash inside the build container with the repo mounted |
| `make extract DISC=...` | pull binaries out of a disc image |

Two build modes exist and they overwrite each other's `build.ninja` (`make parks`
works on a copy of report mode's, under `build/parks/`):

- **matching** (`make build` / `make check`): `INCLUDE_ASM` pulls the original
  assembly in, output must be byte-identical.
- **report** (`make objdiff-config` / `make report`): `INCLUDE_ASM` expands to
  nothing, so each `.o` holds only the source we have written (C, and the
  `ASM_SOURCE` assembly), and objdiff compares it against `expected/`. This is the mode for iterating on a function. Parked bodies
  are not compiled here (`make objdiff-config` removes the `-DNON_MATCHING` that
  gears adds), so they never count as progress.

Every `make build|check|objdiff-config|report` starts with a clean, so `asm/`,
`expected/` and `build/` are regenerated each time (`objdiff-config` ~20 s). Inside a
mode, use `ninja` directly for incremental rebuilds: it sees header edits (the cpp
rule has a depfile) but not edits to an assembly source or asset a unit includes, and
after a `CACHE=1` build its first run of a target recompiles it. `diff_func.sh`
always recompiles its unit.

### Modifiable builds

`build/out` is the matching link: fixed addresses, byte-identical. The tools below
are for changing the game. Each script's docstring is the full description.

**Shiftable build** (`tools/scripts/shiftable.py`). `make shiftable` relinks the
matching build's objects into `build/shift/out` so that code and data may change
size; `build/out` is left as it was. Run it once on unmodified sources first: that
records the original layout in `shift_layout.tsv` (untracked), which later, modified
builds read. `make shiftable-check` requires the two builds to be identical, which
holds on unmodified sources. `build/shift/anchored.tsv` lists the addresses that no
object defines and that are written as section plus offset: each is a definition
still missing from a source. `make shift-test` (`shift_test.py`) inserts padding,
relinks and reports every reference that did not follow (`build/shift/report.tsv`),
and every word splat read as a pointer inside compressed data or a font, which a
relink would rewrite (`config/reloc_addrs.txt` takes such a relocation back).

**Modified sources** (README "Modified builds"). `make shiftable` compiles the objects
itself, because the matching link need not succeed once a binary refers to something new.
**Mod test** (`make mod-test`, `tools/modtest/`): patches that grow code, data, bss,
strings and a struct and add calls between binaries, each built in a scratch copy, booted
(with a forced visit for an overlay the opening does not load), and checked in RAM. A patch that stops applying after a source edit is rewritten to say the
same thing against the new source.

**Memory map.** `config/memory_map.txt` says what each binary must end below, image
plus bss, and which overlays load where the exe's bss ends; load addresses stay in
the `config/<bin>.yaml` `vram`s. `tools/scripts/memory_map.py` checks it in
`make check` and in the shiftable link.

**bss.** Each linker script splat writes defines `<segment>_BSS_START`, `_END` and
`_SIZE` around the `NOLOAD` bss (`<segment>` is `main` for the exe, the overlay's
name otherwise). The size comes from `bss_size` and the bss subsegments of
`config/<bin>.yaml`. A `bss4` subsegment (`tools/splat_ext/bss4.py`) starts bss on
the word boundary where data ends, and it still follows the data when that grows.

**Disc image** (`tools/scripts/build_disc.py`). `make build`, then `make disc`
(`DISC=<original .bin of either disc>` if it is not under `disc/disc1/`) writes
`build/disc/`. It needs the original image. A matching build gives an identical
image; a binary that no longer fits is moved on the disc and the file table updated.
`--verify` checks an image; `test_build_disc.py <disc1> [<disc2>]` tests the writer.
Room on the disc is not room in memory.

**Boot test** (`tools/scripts/boot_test.py <image.cue>`). Boots an image headless and
compares RAM with the binaries that should have loaded. It needs PCSX-Redux
(`$PCSX_REDUX`, or `~/Applications/PCSX-Redux.app`). It only reaches the opening
movie: a pass shows that the executable booted and loaded the `movie` and
`movie_player` overlays, nothing about the rest of the game. `--binaries disc`
compares with the originals instead of `build/out`.

**Assets.** Game data is never written into the source (section 6). `INCLUDE_ASSET`
(`include/include_asm.h`) places bytes from an extracted binary at build time, where
the definition would be, beside an `extern` declaration.

## 3. Contribution loop

Every edit keeps every output byte-identical. This loop is how a function stays
matching while you rename, retype or rewrite it.

### 3.1 Pick a target

The open work is listed in section 8; `reports/placeholders.tsv` counts the names
still owed per binary and header directory.

### 3.2 Read the target

The assembly is `asm/<bin>/matchings/<unit>/<Func>.s` after `make objdiff-config`
(`nonmatchings/` for a stub or park). Also
read: the surrounding C in the unit (types already recovered, helpers already
matched), `config/symbol_addrs.<bin>.txt` for every symbol the function touches,
and the headers under `include/` for the structs involved. Callers and callees
tell you parameter types; search for the function name across `src/`, and run
`python3 tools/scripts/ghidra_info.py <Func>`:
it gives the argument count, the constants each caller passes, and the struct
offsets the function touches. Known limits: BIOS/syscall stubs report wrong
argument counts, accesses through a pointer held in a local show as `other`, and
calls from the main exe into an overlay or between overlays are not recorded.

### 3.3 Write the C

Edit the definition in place. Functions in a unit must stay in address order. Follow
**Conventions** below. Resist pasting a decompiler's output unchanged: write what the
original programmer plausibly wrote, then adjust for the compiler.

### 3.4 Diff

```sh
make objdiff-config                                    # once per session, or after make build/check
tools/scripts/diff_func.sh field/main/misc3 <Func>          # rebuilds that unit, side-by-side diff, exit 0 on MATCH
```

`<unit>` is the path under `src/` without `.c`. The script rebuilds only that
unit with ninja (a second or two) and shows the diff with the original on the left
and your compile on the right, then one of three verdicts:

- `MATCH` (exit 0): identical once relocations are applied: the same registers,
  immediates, addresses, branch targets and jump-table cases. How a symbol is spelled
  does not matter (`g_Block+0xA0` against the splat-named address of the same bytes;
  objdiff may stay at 99.9x%).
- `RELOC-ONLY` (exit 1): identical but for a symbol with no known address (a unit's own
  `.rodata` or `.bss`, shown as `{name+addend}`). This is not yet a match: the linked
  bytes decide, so run `tools/scripts/check_bin.sh <bin>`.
- `MISMATCH` (exit 1): anything else.

The diff of a long function is cut at 400 lines; `--full` lifts that. If `tools/objdiff/objdiff-cli`
exists (a native objdiff build, gitignored; download the release for your platform
from <https://github.com/encounter/objdiff/releases>, on macOS then
`xattr -c` and `codesign --force -s -` it) the function's fuzzy match percentage is
printed too, which is the number to watch when you are far from matching. Iterate
here; this is the inner loop. Common knobs when the structure is right but details
differ:

- register allocation and instruction order: change the order of local variable
  declarations, split or merge temporaries, turn a repeated field load into a
  local (or the reverse), use `++i` vs `i++`, swap operands of commutative ops.
- signed vs unsigned extensions (`sll/sra` pairs, `andi 0xff`): the type of a
  parameter or field is wrong. `char` is unsigned by default here (`-funsigned-char`).
- `addiu`/`lui` pairs vs `gp` relative loads: the unit's `-G` setting or whether a
  global is in `.sdata`/`.sbss`. Check `gears.toml` and how the symbol is declared.
- division or modulus expanded inline: `--expand-div` is a per-preset maspsx flag.
- a different compiler is in use for the unit. `gears.toml` presets select gcc
  2.6.3, 2.7.2 or 2.7.2-cdk per path prefix; `try_flags.sh` (below) settles it in
  a second.

**Idioms this codebase has taught us** (each one was worth several functions):

- A constant the original loads **once** into a call-clobbered register before a
  `switch` (`li v1,0xA0`, `li a2,0x70`) will not come from a literal in each
  branch. Assign it to a source local before the `switch`: gcc does not fold a
  local back into a per-block constant.
- A divisor or argument that the original passes with a plain `move`/`div` and no
  `andi`/`sll`-`sra` pair wants the narrow **signed** type (`s16`), so gcc knows
  the value is non-negative after the `lbu`.
- Whole-word read-modify-write of a script flag: go through the union's scalar
  member (`actor->scriptFlags.flags`) and not the bitfields, or the branch and
  delay-slot chain comes out different.
- `addu` operand order follows the C expression order: `(i + p->array)->field`
  emits `addu $v0,$v1,$v0` (index first), `p->array[i].field` does not.
- `long tmp[3]` passed as `(VECTOR*)` gives the original's 32-bit `sw`/`lw`; a
  `VECTOR` local gives `sh`.
- Repeated `&g_Symbol[index]` that the original re-forms with a fresh
  `lui`/`addiu` each iteration: gcc CSEs it. Keeping a pointer local makes it
  worse (gcc hoists the loads); this one is still unsolved.

### Parks

A body that does not match yet is kept as real code next to its stub:

```c
// what still differs, and what was tried
#ifndef NON_MATCHING
INCLUDE_ASM("asm/<bin>/nonmatchings/<unit>", Func);
#else
<declarations only this body needs>
<the body>
#endif
```

- The default build takes the `INCLUDE_ASM`. One body per park; other attempts are
  comments in the note.
- `tools/scripts/park.py repark <file> <Func> --note "..."` wraps a live definition;
  `park.py unpark <file> <Func>` makes the body live again.
- `diff_func.sh` and `permute.sh` work on a parked function as it is, so iterate
  inside the `#else` branch and un-park once it matches.
- `make parks` compiles every body and writes `reports/parks.tsv`: unit, function,
  whether it compiles (and the first error), fuzzy percent, our size, retail's size,
  whether they are equal. That file is the source of truth for how close a park is;
  do not record percentages by hand. Run it after changing parks or a header they
  use, and commit the file.
- A body that cannot be made to compile goes under `// PARK_BROKEN: <error>` and
  `#if 0` inside the `#else` branch.

### 3.5 Verify the whole build

```sh
make check
```

Every output must print `OK` (25 of them). This is the only definition of "matched". If a
function diffs clean but `make check` fails, the usual cause is data: a global you
defined moved or resized, a `.rodata` string or jump table moved, or an unnamed
symbol was still referenced from asm elsewhere.

### 3.6 Record symbols and types

- New names go in `config/symbol_addrs.<bin>.txt` (`Name = 0x8XXXXXXX; // type:T size:N`)
  and are declared in a header under `include/`. Rename `func_`/`D_` symbols and
  `unk<offset>` fields as soon as you know what they do; naming is as valuable as
  matching. `tools/scripts/rename_sym.py --bin <bin> Old=New` renames a function or
  global of one binary (overlays share addresses, so the same `func_`/`D_` name means
  different things in different binaries); a field is renamed by hand in its struct
  and at each use. The counts in `reports/placeholders.tsv` (`make placeholders`) are
  owed work, except those for `D_` globals and `unk` fields that are only written
  or never referenced (`*_written`, `*_unused`): the C shows no evidence to name
  them from yet. The summary line reads `D_ N read (+W only written, +U never
  referenced)` and `N unk fields read (+W only written, +U never accessed)`.
- Field overlay symbols go in `symbol_addrs.field.txt`; main-exe symbols the
  overlay uses stay in `symbol_addrs.slus_006.64.txt` (the overlay configs include
  both).
- Struct layouts belong in headers with offset comments and a size comment.

### 3.7 Checkpoint

Commit when `make check` passes and the change is coherent: one function, one
cluster, or one unit's worth of matches plus the symbols and headers they needed.
Commit message: what was matched or renamed and anything learned about the unit
(compiler, flags, a struct). Do not commit generated directories (`asm/`, `build/`,
`expected/`, `linker/`, `objdiff.json`, `build.ninja`), anything in `disc/`, or
notes. After a batch, `make progress-publish` updates the public progress page.

## 4. Conventions

**Types** (from `include/types.h` and the Psy-Q headers):
`char`/`short`/`int` for game code where signedness does not matter;
`u_char`/`u_short`/`u_int` for unsigned; `s_char`/`s_short`/`s_int` only when a
signed type is needed to match; `u8`..`u32`, `s8`..`s32` for SDK code or when the
width is semantic; `mem_addr` for an address held in an integer;
`undefined8/16/32` for fields whose type is not yet known.

**Structs**: every field gets an offset comment, the struct a size comment.
Unknown fields are `unk<offset>`, padding `pad<offset>`. `unk<offset>` is a
placeholder for a field nobody has understood yet, not a naming style: once a use
shows what the field holds it is renamed (`count`, `flags`, `pNext`), and an opaque
span such as `u8 unk4[0x18]` that code reaches into with casts is split into the
fields those accesses imply.

```c
typedef struct {
    /* 0x0 */ u_short x;
    /* 0x2 */ undefined2 unk2;
    /* 0x4 */ u_short z;
    /* 0x6 */ u16 pad6;
} Vector; // Size: 0x8
```

**Names**: functions are PascalCase with an area prefix (`FieldLoadUITextures`,
`ShopMenuParseNumberToDigits`, `HeapGetBlockUser`). Globals are `g_Name`.
Pointer parameters and locals are prefixed `p` (`pHeapBlock`). Unrecovered
functions stay `func_<addr>`, unrecovered data `D_<addr>`. Both, like `unk<offset>`,
mean "not understood yet". Matched C that still reads `D_<addr>[i]` or
`pRow->unk4` is owed a name as soon as the code around it shows what the thing is,
and never before: a name needs a use in the code as evidence, and a wrong name is
worse than a placeholder. Fields are lowerCamelCase. A name that restates the type
or the address (`g_ByteTable`, `field4`) is not an improvement.

**Constants**: a number that means something is written as a named constant, not
as the raw value the disassembly shows. `if (stat > 0x63) stat = 0x63;` matches and
says nothing; `if (stat > MENU_STAT_PERCENT_MAX) stat = MENU_STAT_PERCENT_MAX;` is
what was typed. This covers limits and caps, counts and sizes, ids (items, states,
modes, commands, resources), flag bits and sentinels.

- `#define AREA_THING_MAX 99`, upper snake case with the area prefix, in the style
  of `FIELD_OT_MAX_SIZE` and `SHOP_RES_ITEM_DATA`. A `#define` of the same value
  puts the same token in front of the compiler, so it cannot change a byte.
- Write the value in the base a programmer would have: decimal for quantities
  (`99`, `250`, not `0x63`, `0xFA`), hex for bit masks, flags and addresses-in-data.
- A constant used by one `.c` file is defined at the top of that file, below the
  includes. One that describes a struct or table in a header, or is used from
  several files, lives in that header beside the declaration. Use a constant that
  already exists rather than defining a second one, and use `sizeof` or the array
  dimension instead of a number that only repeats a declared size.
- One constant per meaning, not per value: two limits that both happen to be 99
  are two names unless the code shows they are the same limit.
- The evidence rule for names applies. Name what the use demonstrates (a value a
  stat is clamped to is that stat's maximum). A name that restates the value
  (`VALUE_63`, `CONST_FA`, `NINETY_NINE`) is not a name, and a guess at the game's
  meaning is worse than the number. Where the code does not show what a value
  means, leave the literal, in its natural base.
- Not constants: `0`, `1` and `-1` used as plain arithmetic or as TRUE/FALSE/NULL
  (use those), shift counts and byte masks in arithmetic (`>> 8`, `& 0xFF`),
  fixed-point and GTE math, and struct offsets (those are missing fields, see
  **Structs**).

**Files**: `#include "common.h"` first. Data definitions are grouped under a
section comment (`// .sbss`, `// .rodata`, `// .data`) in address order. Keep a
matched function free of analysis debris: no commented-out alternatives, no
"TODO match", no address banners. A near-miss body is kept as a park (section 3),
never as a comment.

**Macros**: `INCLUDE_ASM(FOLDER, NAME)` includes `FOLDER/NAME.s` through inline
asm (`include/include_asm.h`). `INCLUDE_RODATA(FOLDER, NAME)`
does the same for a `.rodata` symbol that no stub of the unit references. Both expand
to nothing under `SKIP_ASM`, `M2CTX` and `PERMUTER`.

**Assembly source**: a function that is assembly in the original (hand-written, or
Psy-Q library assembly) is `ASM_SOURCE("src/<bin>/<unit>", Func);` in its unit's C
file, at its place in address order, and `src/<bin>/<unit>/Func.s` is its source: a
header comment with the prototype, what it does and what marks it as assembly, local
labels named `.L<Func>_<what>` (fragments of one unit are assembled together, so the
prefix keeps them apart), comments on what the code is for. A unit that is nothing
but assembly is a C file of `ASM_SOURCE` lines. Unlike `INCLUDE_ASM` it is part of
every build mode. It is not a way to finish a function that will not match:
`lint_sources.py` rejects an `ASM_SOURCE` function that `config/not_c.tsv` does not
list, and that list comes from instruction evidence alone. `make check` is what
shows an edit to a `.s` left the bytes alone.


### Is the preset wrong? (`tools/scripts/try_flags.sh`)

Before suspecting a struct layout, check the compiler. `try_flags.sh` recompiles
one unit under another gcc / `-O` level / `-G` / `-mcpu` in about a second per
variant, parsing the real flags out of `build.ninja`, and scores the result with
objdiff:

```sh
tools/scripts/try_flags.sh slus_006.64/system/sound SoundSpuMemoryAllocateBlock \
    --gcc gcc-2.7.2-psx --opt -O3 --gp -G0
```

A parked function is screened as parked; no need to un-park it.

Pick a *discriminating* function — one that already matches 100% — and see whether
the candidate reproduces it. This is how the scene establishes a toolchain
(Crash 2's `docs/COMPILER.md` states the method; a version counts only when a
function matches under it and nothing else).

Already settled this way, do not redo:

| Candidate | Result |
|---|---|
| `-mcpu=r8000` (which fixed Crash 2's delay-slot scheduling) | **No.** `slus_006.64` and `field` fail `make check`; gcc 2.6.0's `cc1` rejects the flag outright. |
| gcc 2.8.1 (Psy-Q 4.4, used by Vagrant Story / Chrono Cross / FF8's `snd_*`) | **No.** Switching `Default` to `tools/gcc-2.8.1-psx` fails `make check`; `SoundReset` drops to 96.76%. |
| gcc 2.7.2-cdk + ASPSX 2.67 (Psy-Q 4.1) | In use: `XenoGraphics`. |
| gcc 2.6.3 (Psy-Q 3.5) | In use: `XenoLibrary` and every other preset that once used 2.6.0. |
| gcc 2.6.0 | **No**, nothing uses it. Reloads a spilled stack argument with `lw` where retail has `lbu`/`lhu`; shapes such as `do {} while (0)` had been added to live code to hide it. |

To re-test 2.8.1 (or add 2.8.0 for Psy-Q 4.3), the prebuilt PS1 compilers are
release assets of <https://github.com/decompals/old-gcc> (tag `0.17`,
`gcc-2.8.1-psx.tar.gz`, sha256 `f6f6e883942d4d3289d048236c672e71ed410e546aaae8ff655952f1567e1be0`,
Linux i386 static). Untar into `tools/gcc-2.8.1-psx/` and either use `try_flags.sh
--gcc gcc-2.8.1-psx` or add a preset; pair it with `--aspsx-version=2.79`.

### A unit carries ONE preset: screen it, then either switch it or split it

Presets are keyed per file in `gears.toml`, so a unit whose functions want two
different compilers cannot be matched as one file. Two commands decide what to do,
and both are cheap (one compile each):

```sh
tools/scripts/try_flags.sh <unit> --all                        # score EVERY C function
tools/scripts/try_flags.sh <unit> --all --gcc gcc-2.7.2-cdk-psx # ... under the candidate
```

Read the two lists side by side:

- **every function 100.0 under the candidate** -> switch the unit: add a per-file key
  to the candidate's preset (`paths = [ "battle/main/misc28.", ... ]`) and move the
  path out of the old preset. No new files. Then un-park every body the switch made
  exact (`try_flags.sh` screens a parked function as parked).
- **some functions below 100.0 under the candidate** -> split the unit (below).

Only *C-defined* functions constrain the split: an `INCLUDE_ASM` stub is retail asm
and ignores the preset, so it belongs to whichever run is adjacent — put the stubs
with a known parked body for the candidate compiler on the candidate's side.

**The split** (the overlays no longer need one: each is one configuration, or for battle
three contiguous ones):

1. `config/<bin>.yaml`: replace the unit's `[<offset>, c, <unit>]` range with one `c` range
   per run of same-preset functions. Ranges start at a function's **file offset**, and the
   function after the last one of the unit starts the next unit's range, so the ranges
   tile the old range exactly.
2. Create the new files: the old name keeps the head, and each later run gets its own file.
   Each is a full TU: `#include "common.h"`, the `extern`s and the typedefs **that its own
   functions use** — a typedef declared halfway down the original file has to be repeated in
   the file that needs it.
3. Splat gives each new file its own asm directory, so the new file's `INCLUDE_ASM`
   paths name the **run**, not the old unit.
4. `gears.toml`: one **per-file** path key per run (never a directory key plus a
   per-file key for the same tree). The new preset entry goes at the end of the file so it
   wins over the one listing the old path.
5. `make check` before touching any C: the split must be byte-identical. Then un-park.

Parked bodies are usually already written, so the un-park is minutes per unit, not
hours. A body whose compiled size is wrong can still read objdiff 100.00%, so the
gate after un-parking is `make check`.

## 5. Compiler presets (`gears.toml`)

| Preset | gcc | Flags that differ | Applies to |
|---|---|---|---|
| Default | 2.7.2-psx | `-O2 -G8`, maspsx `--use-comm-section` | everything not listed below |
| PSY-Q | 2.7.2-psx | `-O3 -G0`, maspsx `--aspsx-version=2.56 --expand-div` | `slus_006.64/psyq/`, `movie_player/psyq/` |
| PSY-Q-Stream | 2.7.2-psx | `-O2 -G0`, maspsx `--aspsx-version=2.56 --expand-div` | `movie_player/psyq/libcd/stream` |
| XenoLibrary | 2.6.3-psx | Default flags | `system/sound`, `system/temp3_b`, `system/battle_scene`, `shop_menu/main/misc`, `member_change_menu/main/misc`, `gear_shop_menu/main/{main,render}` |
| XenoArchive | 2.6.3-psx | `-G0`, maspsx `--expand-div` | `graphics/line_scroll`, `system/libarchive`, `system/archive` |
| XenoGraphics | 2.7.2-cdk-psx | maspsx `--aspsx-version=2.67` | `system/{work_list,rendering,animation_scripts,graphics,temp1,temp2,temp2_b}` |
| XenoMain | 2.7.2-psx | `-G0` | `main/`, `system/{kernel_menu,temp3,menu,model,system,controller,font,archive_b}` |
| XenoLibraryDiv | 2.6.3-psx | maspsx `--expand-div` | `lib_gear/main/main` |
| XenoWorldMap | 2.7.2-psx | `-G0`, maspsx `--dont-expand-li --expand-div` | `world_map/` |
| XenoBattling | 2.7.2-psx | `-G0` | `battling/` |
| XenoBattle | 2.6.3-psx | `-G0` | `battle/main/misc1` .. `misc20`, `battle_end/`, `battle_start/main/misc{1,3}`, `battle_event/main/misc{1,2,3}`, `battle_debug/main/misc1`, `battle_select/` |
| XenoBattleDiv | 2.6.3-psx | `-G0`, maspsx `--expand-div` | `battle/main/misc21` .. `misc25` |
| XenoBattleTail | 2.7.2-cdk-psx | `-G0`, maspsx `--dont-expand-li` | `battle/main/misc26` .. `misc35`, `battle_start/main/misc{2,4,5}`, `battle_event/main/misc4`, `battle_effect_*/`, `battle_debug/main/misc2` |
| XenoMenu260 | 2.6.3-psx | `-G0` | `menu/`, `name_entry/` |
| XenoField | 2.7.2-psx | `-G0` | `field/`, `field_debug/` |
| XenoMovie | 2.6.3-psx | `-G0`, maspsx `--expand-div` | `movie/`, `movie_player/main/` |

A path key matches anywhere in the unit's path, so `menu/main/misc1.` would also claim
a `shop_menu/main/misc1.`: check a new key for that.

Common `cc1` flags: `-mips1 -mcpu=3000 -funsigned-char -fpeephole -ffunction-cse
-fpcc-struct-return -fcommon -fverbose-asm -msoft-float -mgas -fgnu-linker`.
If a whole unit refuses to match on register allocation or `gp` usage, suspect
the preset before suspecting your C, and add a preset entry rather than hacks.
The decomp.me preset "Xenogears" (<https://decomp.me/preset/171>) mirrors Default
and is handy for sharing a scratch, but the local `diff_func.sh` loop is faster.


### Unit rodata: the most common way a 100% match breaks the link

`objdiff` compares objects; the linker is the real gate. The trap that has cost
this repo the most time: **a unit's `.rodata` often lives in the asm of the very
function you are converting.** When you turn that function into C, those bytes
disappear, the overlay shifts, and `make check` fails while objdiff says 100%.

Check before converting:

```sh
grep dlabel asm/<bin>/matchings/<unit>/<Func>.s   # or nonmatchings/
```

If the stub's `.s` defines data labels, the data has to move to C in the same
commit. Rules that make that work:

- **`const` is mandatory.** `u8 D_x[0x10] = {...}` lands in `.data`; `const u8
  D_x[0x10] = {...}` lands in `.rodata`. Getting this wrong is not subtle-looking
  but it is exactly the difference between linking and not: with a non-const
  array, a unit's switch jump tables become its only `.rodata`, they move to the
  start of the unit, and everything shifts (`shop_menu`, 0x10 bytes).
- **cc1 emits named `.rodata` objects before the jump tables it generates for
  `switch`es**, in declaration order. So if the original layout is
  `[named data][jump tables]`, plain C in file order reproduces it.
- **C `.rodata` lands before asm `.rodata`** in the same object, because the asm
  is `.include`d at each function's wrapper in `.text` and its `.section .rodata`
  switches section at that point. So if the original layout is
  `[asm-owned data][C data]`, you cannot reproduce it by defining only the C
  part: every asm owner in the unit has to move to C in the same change.
- **Only `misc2`'s yaml range is a lie.** `linker/<bin>.ld` places
  `build/src/<unit>.c.o(.rodata)` at the unit's rodata address, so converting the
  whole family in address order with the constants as `const` needs no
  `config/*.yaml` edit at all, and partial in-order progress is layout-safe.
- Do not reach for section attributes, `#pragma` or per-object hacks. If the
  ordering cannot be expressed, leave the function as `INCLUDE_ASM` and say so in
  a comment; a wrong layout costs a whole overlay.


### Switch jump tables in overlays: `own_rodata.py`

Overlays keep all `.rodata` in one asm blob (`[0x0, rodata]`), so a C `switch` made
cc1 emit a second table and `make check` failed with every function at 100%. Fix once
per unit, BEFORE converting any of its jtbl stubs:

```sh
python3 tools/scripts/own_rodata.py --report <bin>   # dry run, one line per unit with jtbl stubs
python3 tools/scripts/own_rodata.py <bin>/<unit>     # or --all <bin>; edits config/<bin>.yaml
make check                                           # must stay all OK with no C changes
```

It carves the unit's table range out of the blob (`[off, .rodata, <unit>]`, as field.yaml
does); splat then puts each `jtbl_` into the `.s` of the stub that uses it. Convert stubs
as usual (`diff_func.sh` shows `jtbl_X` vs `.rodata` operands, expected) and judge with
`check_bin.sh <bin>`. Tables are emitted after their function in file order, so mixing
converted and unconverted stubs is safe. Applied to battle (23 units), battling (10),
world_map (11), menu (5), and the main exe (`slus_006.64/system/controller`, round 713:
`SystemVPrintf`'s table sat in the generic `[0x9358, rodata]` blob); `make check` stays all
OK. Proven: `battle/main/misc12`
`BattleAdvanceSlotMenuStateGearAbility` matched with the other 10 stubs still asm. The main exe needs its
segment's file start: a yaml subsegment offset is a FILE offset, so vram `A` is at
`A - vram_base + 0x800` there (overlays start at 0). Before round 713 the tool wrote
`A - vram_base`, which cut the range 0x800 early and swallowed the following strings.

Limits: run it before converting (it finds tables through the stubs' `.s`; a converted
stub's table is invisible, so an edge table would be left out of the range). Refused:
`FOREIGN` (a string/data label sits inside the range; needs hand work), `ORDER` (tables not
in function-address order), `NOBLOB`. A converted stub's own string literals are untested.

For `FOREIGN`, edit the yaml by hand: a unit's `.rodata` range is contiguous, so it must
hold everything between its first and last table. A label some stub of the unit references
travels in that stub's `.s` (`movie/main/misc1`). A label no stub of the unit references
gets an `INCLUDE_RODATA` line between the two stubs whose tables surround it
(`battling/main/misc2`). cc1 aligns every table to 8 within its object, so two tables whose
retail offsets differ by a non-multiple of 8 need two units (`battle/main/misc29_b`).

### The GTE macros had the wrong DMPSX revision, twice (both fixed)

`include/psyq/inline_c.h` shipped the **4.3** spelling of the DMPSX macros. Retail
was built with the **3.x** revision, and the difference blocked about 40 functions:

- Type-2 commands: 4.3 emits `nop; nop; .word 0x...`; 3.x emits **one** `nop` plus
  the canonical COP2 word (`gte_mvmva(1,0,0,0,0)` is `0x4A480012`, not `0x020013BF`).
- Read-backs: 4.3 only has `swc2`-to-memory stores; 3.x reads straight into a GPR
  (`mfc2 %0,$7`, `cfc2 %0,$31`, `cfc2 $8,$24`).
- Matrix loads: 3.x loads five words into `$8`-`$12` and then does five `ctc2`s;
  4.3 interleaves `$12/$13/$14`.

Both revisions now live in the header, the 3.x forms under names like
`gte_stotz_val`, `gte_stflg_val`, `gte_ldsv_gpr`, `gte_stsv_gpr`,
`gte_stlvnl_gpr`, `gte_stlvl_gpr`, `gte_ReadGeomOffset_gpr`.

**The clobber trick matters more than the encodings.** A read-back or store macro
whose scratch registers are declared as **hard-coded clobbers** (`"$2","$3"`) beats
the "return-value coalescing" wall: gcc then copies `a1`/`a2` into `$v0` at the end
(`addu $v0,$a2,zero`) instead of storing through `$v0`. Declaring the same registers
as `"=r"` outputs re-opens the wall. `gte_stlvnl` is deliberately left without the
`$2` clobber because `lib_gear`'s matched code depends on that shape.

Where retail loads incoming stack arguments after the GTE command (the
`NormalColor*3` family), the `*_stack` store forms reproduce it; gcc otherwise
materialises them in the entry block. Hand-written `mtc2`/`mfc2`/`addi` with no
macro equivalent was never C and is `ASM_SOURCE`.

## 6. Hard rules

- Matching means `make check` passes. Never edit `config/checksum.sha`,
  `expected/`, or the extracted binaries to make it pass.
- No inline assembly in game code, no `#pragma`s, no per-function compiler flags.
  A function either matches as C or stays `INCLUDE_ASM`; `ASM_SOURCE` (section 4)
  is only for what `config/not_c.tsv` shows was never C. Assembly is otherwise allowed only
  inside a header macro that reproduces a macro of the original source: the Psy-Q
  GTE macros (`include/psyq/inline_c.h`, `inline_o.h`), the debug break
  `pollhost()` (`include/psyq/libsn.h`), the stack switch pair `SetTempStack` /
  `ResetTempStack` (`include/system/temp_stack.h`) and `STORE_RETURN_ADDRESS`
  (`include/system/return_address.h`). Hand-written SDK assembly is never
  transcribed into C. `lint_sources.py` (part of `make check`) rejects
  `asm volatile` blocks and `register ... asm("$N")` locals in `src/` (but see the
  marked reconstruction below).
- The source must be plausible: something a programmer could have written,
  directly or through a macro. `make check` passing is necessary, not sufficient.
  A construct whose only purpose is to steer the compiler is a probe: nested
  `do { } while (0)`, a `do { } while (0)` that exists to raise one variable's
  register priority, identical `if`/`else` arms, dead stores, `volatile` reads of
  ordinary memory, `-(-x)`. A function that matches only with a probe stays parked
  with its best plausible body, and the park note records the probe as a lead on
  what the compiler needs (more references to a variable, a deeper loop, a
  barrier), so the next attempt looks for the natural source that supplies it.
  A `volatile` declaration in a header under `include/` whose comment (same or previous
  line) names the interrupt or callback that shares the variable is the variable's true
  type, not a probe; `probes.py` still lists use-site casts and `.c`-local declarations.
- One exception, a marked reconstruction, and only by the owner's decision: a function
  may be unparked with explicit register declarations (`register T x asm("$N");`) under a
  `// RECONSTRUCTED:` comment (listed by `probes.py`) when every other instruction matches
  without help and the registers form a pattern the allocator cannot produce but a
  programmer plausibly would (consecutive registers in declaration order). The single
  instance is `WorldMapDrawClouds`. Dead tests, dead stores, always-zero expressions and
  empty `do { } while (0)` barriers stay parked with their lead recorded. The owner made
  one further exception for the last park, `FieldScriptVMStepActorWalk`: an `if`/`else`
  with identical arms under a `// RECONSTRUCTED:` comment, after the scheduler dumps
  showed a deleted branch at that place and the Japanese build proved identical. A declaration initialiser beside its neighbours'
  (`u_char waited = 0; u_char rebuildWindow = 0;`) is ordinary source, not a dead store.
- Do not hard-code addresses in C; name the symbol in `symbol_addrs` instead. An address
  that does not depend on the link (where a file is read to at run time, the heap's end,
  devkit memory) is a `#define` in `include/system/memory_map.h`; one that moves with the
  link is a linker symbol (`config/memory_map.txt`).
- Do not edit `tools/gcc-*`, `tools/maspsx` (submodule) or `tools/gears/prebuilt`.
  A maspsx fix upstream lacks goes in `tools/patches/maspsx-*.patch`, which
  `tools/scripts/patch_maspsx.sh` applies before every build; it needs a retail function
  as evidence and must leave every other unit's output unchanged.
- Do not commit anything from `disc/`.
- No game assets in the repository, in any form. An asset is content the game's authors
  made as data: scripts and their bytecode, models, textures and palettes, fonts, sound
  banks and sequences, movies, dialogue and menu text, maps, encounter, item and stat
  tables, and the archive table. Such data is extracted from the user's disc at build time
  (splat writes it under `asm/` and `assets/`, both gitignored) or read from the disc at
  run time. In C it gets a name, a type and an `extern`, never an initialiser (where its
  place in a unit's `.data` or `.text` is still wanted, an `INCLUDE_ASSET` line beside the
  `extern` takes the bytes from the extracted binary, `include/include_asm.h`), and it is
  not transcribed into an assembly source, a script, a test or a comment either. What does
  belong in source is what the program is written around: function-pointer and dispatch
  tables, the strings code prints, and constants. When it is unclear which a table is,
  leave it extracted and ask.
- Keep `symbol_addrs` and headers in sync; a name that exists in only one place
  breaks the next person's build.
- Prefer defining a global in the unit that owns it (per the splat yaml section
  layout) over `extern` crutches.

## 7. Working with agents

Context is the scarce resource, so split work by **unit**, not by function:
two agents editing the same `.c` file will conflict. A workable pattern for an
orchestrator:

1. Run `make objdiff-config` once, then group the open work by file
   (`reports/placeholders.tsv` shows where the names are owed).
2. Give each worker one unit and the exact list of functions, names or types to work
   on, with the relevant symbol file and headers named. Workers edit only that unit,
   its header and `symbol_addrs`, and verify each changed function with
   `diff_func.sh`. They do not run `make build`/`check`/`objdiff-config` (those wipe
   shared state).
3. The orchestrator integrates, runs `make check`, resolves any data layout
   fallout, commits, and publishes progress.

The harness for that loop is checked in and should be used rather than rebuilt:

```sh
make objdiff-config                                 # clones need report mode
tools/rounds/clone.sh new   misc sound temp2 ...    # cp -ac clones, ~/xw/r-<tag>
#   launch the lanes, each owning files no other lane owns, and wait
tools/rounds/clone.sh merge misc sound temp2 ...    # merges committed work only
make check                                          # the gate
tools/rounds/clone.sh reset misc sound temp2 ...    # same clones, next round
```

`tools/rounds/name-brief.js` (read-only; proposes function and global names for
`rename_sym.py --bin`), `tools/rounds/field-brief.js` (clones; renames and splits
`unk` struct fields and proves the build) and `tools/rounds/const-brief.js` (clones;
replaces raw numbers in matched C with named constants and proves the build) are the
ready-made briefs. `PROMPT.md` is the orchestrator's prompt, which
`tools/scripts/pi_loop.sh` runs repeatedly. The measured C idioms from matching are
in `tools/rounds/levers.md`, looked up by symptom with `tools/scripts/lever.py
<words>`: read them when an edit stops matching, add one when you learn one.

Give workers the facts, not the hypothesis: the files they own, the symbol files and
headers that go with them, and the conventions above. Ask them to report exactly what
changed, what did not and why, and every symbol they named.

Cheap models do well on symbol recovery and other narrow, checkable edits. Reserve
expensive models for work that spans many units, such as a struct layout that units
disagree about.

**Models.** Workers run on `lunaroute/deepseek-4.1-flash-background` (the
`-background` lunaroute model), except the two foreground lanes that every script
under `tools/rounds/` runs on `lunaroute/deepseek-4.1-flash` (the plan allows two
foreground agents at a time; the scripts start a queued worker on a lane as soon as
it frees up, see `FG_MODEL` there). The `-background` model is the pi-subagents
`subagents.defaultModel`, so an unqualified launch already picks it; there is no reason to name a
per-provider model such as `anthropic/claude-sonnet-4-*` — that routes through
OpenRouter, which is out of credits and fails every worker with a 402 before it
writes anything. Pass `model` explicitly only to override this.

## 8. Where the work is

Matching is complete: no `INCLUDE_ASM` stub and no park is left. Every function is C
or, for the ones `config/not_c.tsv` lists, assembly source (`ASM_SOURCE`). The open
work is:

- **Names and constants**: `func_`/`D_` symbols, `unk` fields and raw numbers that the
  code can now explain (`reports/placeholders.tsv`; `tools/rounds/name-brief.js`,
  `field-brief.js` and `const-brief.js`).
- **Types that agree across units**: one declaration per object and per function, in
  the header that owns it, instead of per-unit views and local `extern`s.
- **Data and bss into C**: the data segments splat still emits under `asm/`, within the
  no-assets rule (section 6).
- **A relocatable (shiftable) build**: `make shiftable` links it and `make shift-test`
  reports the references that do not yet follow (section 2).
- **Booting changed builds**: `make mod-test` boots modified builds from power-on to the
  field menu and into seven more overlays by forced visits; the movie player, the battle
  extras, the debug overlays and disc 2 are unproven (section 2).

## 9. Adding an overlay

1. Add it to `tools/scripts/overlays.yaml` if missing, run `make extract`.
2. Copy `config/overlay-template.yaml` to `config/<name>.yaml`, fill in the
   placeholders (sha1 from `shasum disc/<name>.bin`, load address, size). Add its
   limit to `config/memory_map.txt`.
3. Add `config/symbol_addrs.<name>.txt`, `src/<name>/`, the overlay to
   `overlays` in `gears.toml`, a category in `tools/objdiff/config.yaml`, and its
   expected sha256 to `config/checksum.sha` once it links byte-identical.

### The overlay recipe that actually works (world_map, one sitting)

`config/world_map.yaml` is the reference; copy it rather than the template.

1. `shasum disc/<name>.bin` for the sha1; the load address is the one the code that
   loads it uses (`reports/overlays.md` lists those of the small overlays) and `0x80059170` is the `gp`.
2. Start with the whole code span as ONE `asm` subsegment plus
   `[<size-3>, databin]` and `[<size>]`. This *links* but fails with
   `undefined reference to D_XXXX` — that error is splat telling you the tail of
   the "code" is data.
3. Split the head and tail: `[0x0, rodata]` (splat auto-detects the length; the
   first `glabel` in the disassembly is usually a `D_` at offset 0, so code starts
   at the first `func_` glabel, unless a "D_" label there is compiled code: an
   overlay's entry function, called only through the main exe's table, disassembles
   as `.word`s, so look for a `27BD....` stack adjustment), `[<first func>, asm]`, `[<just past the last
   function>, data]`. A `data` subsegment auto-detects a length that ends on a
   4-byte boundary, so set the `databin` start to that aligned end, not to the
   "real" data end — otherwise the output comes up 1-6 bytes short and `cmp`
   reports EOF (this was the last bug in world_map).
4. Verify with `cmp build/out/<name>.bin disc/<name>.bin` (silent = good) and add
   the sha256 to `config/checksum.sha` so `make check` gates it from then on.
5. Carve: append every `glabel` symbol from `asm/<name>/<offset>.s` to
   `config/symbol_addrs.<name>.txt`, write `src/<name>/main/miscN.c` with one
   `INCLUDE_ASM("asm/<name>/nonmatchings/main/miscN", Func);` per function in
   address order (25 per unit), and replace the `asm` subsegment with one `c`
   range per unit at the function's **file offset** (the first hex field in the
   disassembly comment, not the vram). Rebuild: bytes must still be identical.
6. `overlays = [...]` in `gears.toml`, a preset for its units, a category in
   `tools/objdiff/config.yaml` (its path ends in `/`, or `battle` would also claim
   `battle_end`; Psy-Q units go under `<name>/psyq/`, listed in the `sdk` category too).
   `check_bin.sh` and `tools/ghidra/run.sh` read `config/checksum.sha`; `make lint`
   expects 25 entries there, so raise `BINARIES` in `tools/scripts/lint_repo.py`.

**An overlay that calls into another one** (`battle_end` into `battle`) lists the host's
`config/symbol_addrs.<host>.txt` between its own table and the main exe's in
`symbol_addrs_path`; splat then names the host's functions and writes their addresses to
`linker/undefined_*_auto`. In the other direction the host's calls go in
`config/overlay_entries.<host>.txt`, which only the host's yaml loads: the overlays share
addresses, and an entry of one is the middle of another's function. `rename_sym.py` knows
both files.

splat only gives the linker the outside symbols that the overlay's own disassembly spells, so C
that names the object itself (`g_BattleSlotMenuStatus[i].level` where retail's operand is the
address of `level`) had nothing to link against. `tools/scripts/host_syms.py`, which the build
runs after gears, appends `PROVIDE(name = address)` for every symbol of the other tables in
`symbol_addrs_path` to `linker/undefined_syms_auto.<bin>.txt`: every host symbol links, and an
overlay's own definition still wins. Do not add an alias symbol for a member of a host struct.
