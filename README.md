# Xenogears Decompilation
[![Progress]][progress site]

[Progress]: https://frioux.github.io/xenogears-decomp/badge.svg
[progress site]: https://frioux.github.io/xenogears-decomp/

A matching decompilation of Xenogears for the PlayStation. The project targets
the US release (SLUS 006.64) and its code overlays, with the intention to target
other releases later. Matching is complete: every function is C or, where the
original was assembly too, assembly source. The open work is names and constants,
types that agree across units, moving data and bss into C, and making modified
builds work: a relocatable (shiftable) build and a disc writer exist, but no
modified game is known to boot yet.

Progress is tracked per binary, unit and function at
<https://frioux.github.io/xenogears-decomp/>.

<img src="https://i.imgur.com/FfAa7QA.png" />

## Contributing

Read [AGENTS.md](AGENTS.md). It is the runbook for both people and LLM agents:
environment, the build modes, the edit-diff-verify loop, conventions, compiler
presets, and where the open work is. Agent-assisted contributions are
welcome and expected; the bar is the same for everyone: `make check` passes and
the C looks like something the original developers wrote.

## Quick start

You need a disc 1 image of Xenogears (USA) as a raw `.bin` (`MODE2/2352`). The
clone directory must be named `xenogears-decomp`: `gears`
(`tools/gears/src/file_system.rs`) locates the project by that name.

```sh
git clone --recursive https://github.com/frioux/xenogears-decomp
cd xenogears-decomp
make extract DISC="/path/to/Xenogears (USA) (Disc 1).bin"   # extracts SLUS_006.64 + overlays into disc/
make check                                                   # builds everything and verifies the checksums
```

**Linux x86_64** builds natively: install `make binutils-mips-linux-gnu
cpp-mips-linux-gnu python3 python3-venv`, create a venv and
`pip install -r requirements.txt`.

**macOS and everything else** builds in Docker (`make` does this for you). On
Apple Silicon use a Rosetta-enabled VM, for example `colima start --vz-rosetta`;
plain qemu emulation is unreliable for the assembler. You also need `cargo` to
build the `gears` metabuild tool natively, and Python 3.10+ with
`requirements.txt` installed for the host-side scripts.

The repository holds no game assets and no disc contents: data is read from your own
disc at build time. So CI cannot build the game; it runs `make lint` and `make test`,
which need no disc. `make help` lists the targets.

## Modified builds

[AGENTS.md](AGENTS.md) section 2 ("Modifiable builds") has the details.

| command | what it does |
|---|---|
| `make shiftable` | relinks into `build/shift/out` so code and data may change size; run it once on unmodified sources first |
| `make shiftable-check` | requires the shiftable build of unmodified sources to equal the matching build |
| `make shift-test` | inserts padding and reports the references that did not follow |
| `make disc` | writes a disc image holding `build/out`; `BUILT=build/shift/out` for a modified build |
| `tools/scripts/boot_test.py <image.cue>` | boots an image in PCSX-Redux (`$PCSX_REDUX` or `~/Applications`) |
| `make mod-test` | builds, boots and checks the example modifications in `tools/modtest/` |

To make a mod, run `make shiftable` once on unmodified sources (it records the original
layout in `shift_layout.tsv`), edit the sources, then `make shiftable` and
`make disc BUILT=build/shift/out`; the image is in `build/disc/`. `make check` will fail
from then on, as it should. Code, data and strings may grow, and you may add functions and
globals to existing `.c` files and call across binaries. The limits:

* Each binary has to end below what `config/memory_map.txt` says; the build refuses otherwise.
* A call into an overlay that the caller's configs do not mention needs a
  `calls <caller> <callee>` line there, and the callee has to be in memory when it runs: the
  build cannot check that.
* A new `.c` file needs a segment in `config/<bin>.yaml`; put new code in an existing one.
* Initialised data still in assembly (`asm/*/data/`) cannot change size; define it in C
  first. An uninitialised global may grow: the build gives it new storage and says so. It also
  warns when a section that other binaries reach into by offset changes size.
* The overlays loaded into the heap (the menus, `movie_player`, `lib_gear`, the battle
  extras) do not clear their bss: initialise their new globals.
* New code in a unit built with small data (`-G8` in `gears.toml`) reaches its small globals
  through `$gp`, which only covers the executable: in an overlay the link fails with a
  truncated relocation. Make the global bigger than 8 bytes or move it.

`make mod-test` (both disc images, about 25 minutes) shows each kind of change working from
power-on to the field menu, and modified code running in the world map, battling, shop, name
entry, member change, gear shop and `lib_gear` overlays (see `tools/modtest/run.py`). The
opening loads none of those seven: they are reached by the forced visits of
`boot_test.py --mode full`, which show that the modified overlay loads and runs from there, not
that playing reaches it. The movie player, the battle extras, the debug overlays and playing on
from disc 2 have not been run modified.

## Mods

A mod is a directory of `mods/`: patches, new sources under `src/` and an optional
`generate.py` for sources derived from your discs. It is applied to a scratch copy of the
tree, so `src/` stays matching.

```sh
make mod MOD=hints            # build/mods/hints/disc1.cue and disc2.cue
make mod-boot-test MOD=hints  # the same, then boot disc 1 in PCSX-Redux and check the mod
                              # (BOOT_DISC=2: disc 2)
```

The original images are taken from under `disc/disc1/` and `disc/disc2/`, or from
`DISC1=` and `DISC2=`. The images made hold game data: keep them to yourself.

`hints` is a "where next" arrow. In the field, while you have control, hold L2 (without R2,
which with L2 changes to gears): a green needle on the compass points at what advances the
story, or at the way out of the map towards it. Where a step needs one thing done before
another, it points at the next of them, by the script variables that say what is done. Four
yellow needles in a cross mean that it is in this map but has no known place. No needle means
the static reading of the scripts behind it (`field_scripts.py hints`) has nothing to point
at, which includes the exits that are scripted events with no place. A map or scene that hides
the compass hides the arrow too. There is no arrow on the world map. It adds about 50 KB to
the field overlay, 48 KB of that the two discs' tables, taken from the field's heap. The byte
`g_ModHintsEnabled` turns it off; no menu sets it yet.

## Writing a disc image

`make build`, then `make disc` puts `build/out/*` back on a disc:

```sh
make disc                                        # disc 1, the .bin under disc/disc1/
make disc DISC="/path/to/Xenogears (USA) (Disc 2).bin"
```

It writes `build/disc/<name of the original>.bin` and a `.cue`. From a matching build the image
is byte-identical to the original, and the tool says so. Changed binaries are replaced in every
copy on the disc, compressed where the game stores them so, with the file table (on the disc and
inside the executable) and the sectors' EDC/ECC updated. A file that no longer fits where it was
is appended after the last one; `tools/scripts/build_disc.py --no-relocate` fails instead.

`tools/scripts/build_disc.py <original.bin> --verify <image>` checks an image against
`build/out` and the original it was made from, and
`tools/scripts/test_build_disc.py <disc1.bin> <disc2.bin>` tests the writer (matching build
required). `build/disc/` is emptied by the next `make build`, so move an image you want to keep.

Room on the disc is not room in memory: `make shiftable` fails if a grown binary no longer fits
where the game loads it (`config/memory_map.txt`). A game in progress keeps the executable it booted
when you swap discs, so make both images from the same build.

## Boot test

`make boot-test DISC=<original .bin of either disc>` writes an image from the relinked (`make shiftable`) build and
boots it headless in [PCSX-Redux](https://github.com/grumpycoders/pcsx-redux)
(`~/Applications/PCSX-Redux.app`, or `$PCSX_REDUX`). `PAD=slus_006.64=0x1000` moves everything
behind the executable's code first; `PAD=field=0x1000` does the same inside an overlay.

| `BOOT=` | What runs | What it shows |
|---|---|---|
| (unset) | 1800 frames with no input | the executable, `movie` and `movie_player` load |
| `field` | from power-on with a blank memory card, by the pad alone: title menu, New Game, narration, the scripted gear battle, Fei's room, the field menu | also `field`, `menu` and `battle`, reached as a player reaches them |
| `full` | `field`, then from Fei's room one run each for the shop and naming menus, the world map, battling, and a battle picked and fought to its results, entered through the retail kernel menu or encounter picker | that each of those binaries loads and starts; weaker evidence, because a test write takes the game there |

Disc 2 starts no game of its own (New Game asks for disc 1), so on it `field` plays to the title
screen, then forces the field into a late map and opens its menu there; `full` makes its visits
from that map.

At each stage the binaries expected in RAM are compared, read-only part only, at their load
addresses; a CPU exception, the game's error screen, a stage not reached or a bad access
reported by the emulator fails the run. `tools/scripts/boot_test.py` can be run by itself on any
image, and `--keep DIR` saves RAM dumps, screenshots and the emulator's log (all game data: keep
them under `build/`, never commit them). Nothing has been run on hardware.

## Portable C for the hand-written routines

Some game routines were written in assembly by the original developers
(`config/not_c.tsv`, class `handwritten`), mostly drawing loops on the GTE. `portable/`
holds a C equivalent of each one that can be expressed in C, for builds that target
something other than the PlayStation. It is outside `src/`, so the matching build never
sees it and the assembly stays the source of truth there.

The tree mirrors `src/`: `portable/<binary>/<unit>/<Routine>.c`, with routines that share
their code in one file. The sources use the game's headers from `include/`. A build for
another target:

- compiles `portable/**/*.c` except `portable/test/`, with
  `-include portable/include/psyq/sys/types.h -I portable/include -I include
  -DSKIP_ASM -DM2CTX -funsigned-char -fno-strict-aliasing -fno-builtin`;
- defines what `portable/include/portable/port.h` declares (the scratchpad, and the
  24-bit address of an object for ordering table links) and the game's globals;
- fills its own `g_ModelPacketTypes` with the `ModelDraw*` functions.

They assume a little-endian host and keep the PlayStation's data layouts. GTE
operations go to the software GTE in `portable/gte/`, which the rest of a port can use in
place of `libgte`'s inline assembly. Where the assembly left values in GTE registers that
no caller reads, the C does not reproduce them; each file says so.

Not written, because C cannot express them. A port supplies these itself:

| routine | what a port needs instead |
|---|---|
| `BattleResumeTask`, `BattleYieldTask` | coroutines: "run this task until it yields" and "yield from the current task", over the `BattleTask`s that `BattleCreateTask` makes (entry point, argument, own stack) |
| `start`, `ResetStackPointer` | the host's own start-up (zeroed globals) and a way back to the top of the main loop with an empty stack (`longjmp`, or a loop that the caller returns to) |
| `FontPrintfThunk` | a `#define` or a variadic wrapper around `FontPrintf` |
| `BattleEffectAddPointPrim` | nothing: no caller, and it cannot have worked (it uses a stack address as a pointer and leaks stack) |

`make portable-test` (part of `make test`) runs `portable/test/run.py`, which after a
matching build runs each retail routine under a small MIPS interpreter and the C compiled
for the host, over generated inputs, and compares all of RAM, the scratchpad, globals and
return values; it reports the retail instructions the inputs never reached. Without
`build/out` it says so and passes. The interpreter's GTE is the software GTE, which
`portable/test/gte_redux.py` checks register by register against PCSX-Redux's (run it
after changing `gte.c`).

To add a routine: write the file, add its globals to `portable/test/support.c`, add a
case generator in `portable/test/tests/`, and aim for every instruction to be reached.
Then break the C on purpose once (a `<` to `<=`) to see that the test notices.

## Field scripts

`tools/scripts/field_scripts.py` reads the field maps straight from a disc image and
disassembles their event scripts (`dis MAP`), checks that every routine of every map
decodes cleanly (`check`), and writes static reports of story progress, map exits and
dialogue to `build/field_scripts/` (`report`):

```sh
python3 tools/scripts/field_scripts.py "Xenogears (USA) (Disc 1).bin" "Xenogears (USA) (Disc 2).bin" report
```

`hints` works out, for every value of the scenario flag, what raises it next (talk to
or touch an actor, enter a zone, or nothing: it happens on arrival), where that is, and
which exit to take from each map to get there. It writes tables and a compact binary
per disc (`hints_discN.bin`, layout in `tools/scripts/psx/field_hints.py`), checks
that every route arrives, and prints counts. It is a static reading of the scripts:
conditions it does not model (items, party, variables set in many places) are recorded
with the hint.

```sh
python3 tools/scripts/field_scripts.py "Xenogears (USA) (Disc 1).bin" "Xenogears (USA) (Disc 2).bin" hints
```

The instruction table is derived from the handlers in `src/field`
(`tools/scripts/gen_field_opcodes.py`). The script's docstring has the details. Its
output is game data: keep it out of the repository.

## Voice line manifest

`tools/scripts/voice_script.py` collects every line a voice could read, the field maps'
dialog and the battle events' text, from your own disc images, decoded and attributed
to the portrait, script actor and speaker label that say who is talking:

```sh
python3 tools/scripts/voice_script.py extract "Xenogears (USA) (Disc 1).bin" "Xenogears (USA) (Disc 2).bin"
python3 tools/scripts/voice_script.py stats   # counts only
```

It writes `build/voice/manifest.jsonl`, one record per text box page; the script's
docstring describes the fields. The manifest is the game's script: keep it out of the
repository. Menu, shop, battle system and world map text is not collected.
`make voice-script-test` runs its tests, with a self-check over the discs named in
`XENOGEARS_DISCS` (colon separated) or found under `disc/`.

`tools/scripts/voice_annotate.py` turns the manifest into a voice-acting script, naming
each line's speaker and noting its delivery:

```sh
python3 tools/scripts/voice_annotate.py prepare   # resolve speakers, write scene packets
python3 tools/scripts/voice_annotate.py prompt 1  # the prompt for annotating packet 001
python3 tools/scripts/voice_annotate.py view 1    # that packet, compactly
python3 tools/scripts/voice_annotate.py merge     # validate annotations, write script.jsonl
python3 tools/scripts/voice_annotate.py cast      # lines per speaker, cast sheet coverage
```

Before any audio, every speaker gets an entry in `cast.json` (gender, age, in-world kind
and origin, a casting note, confidence, and optionally the ethnicity the character is
depicted as, with its own confidence and basis); `voice_cast.py` describes the format.
An entry's `distinct_from` names voices it must not share. Its `portrait` records what
the dialog portraits (`voice_portraits.py extract`) show of the speaker. A line the
annotations give to the wrong speaker is corrected in `overrides.json` under
`segments`, then `merge`; the new speaker may be one only the cast sheet names, such as
another self the game labels alike. A character with two forms
(Emeralda) has a second entry with `form_of`, and `forms.json` beside the sheet marks
each of their lines `child`, `grown` or `either`; `either` lines are voiced in both.
To pick the voice of an `either` line at run time, the game would have to read which
form the player has: the character flag or party membership of character 10 (the grown
form) rather than 6, which the field scripts themselves test.

```sh
python3 tools/scripts/voice_annotate.py cast-prepare  # packets to cast each speaker from
python3 tools/scripts/voice_annotate.py cast-check    # validate cast.json
python3 tools/scripts/voice_annotate.py cast-pools    # share a few voices among the npcs
```

`tools/scripts/voice_portraits.py` writes the portraits the manifest's face ids name, as
PNGs under `portraits/`, to cast by:

```sh
python3 tools/scripts/voice_portraits.py extract "Xenogears (USA) (Disc 1).bin"
```

It works in `build/voice`, which `make clean` removes; keep annotations elsewhere with
`--dir` or `XENOGEARS_VOICE_DIR`. All of it is game data. The script's docstring
describes the files and how speakers are resolved.

`tools/scripts/voice_generate.py` turns the script and the cast sheet into audio with
[Breeze TTS 2](https://huggingface.co/audio-cpp/audio.cpp-gguf) under
[audio.cpp](https://github.com/0xShug0/audio.cpp) (the model's weights are licensed for
non-commercial use). Each voice is designed from a description of the speaker, never from
a recording of a person, and every line is cloned from that one designed clip.

```sh
python3 tools/scripts/voice_generate.py voices                 # voices.json from the cast sheet
python3 tools/scripts/voice_generate.py generate --dry-run     # what would be sent
python3 tools/scripts/voice_generate.py generate --model breeze-tts-2-q8_0.gguf   # with audiocpp_cli
python3 tools/scripts/voice_generate.py generate --server http://127.0.0.1:8080   # or a running server
python3 tools/scripts/voice_generate.py check                  # length, silence, clipping
python3 tools/scripts/voice_generate.py post --server http://127.0.0.1:8080   # cleanup, loudness
```

`generate` can be stopped and run again: it makes only the clips that are missing, and
`--speaker`, `--ids` and `--limit` pick some. `check --transcribe --asr-model` also
transcribes every clip with Parakeet and compares. `post` writes `audio-post/`, keeping
the originals: it has the Sidon model rebuild each voice (`--clean muffled` for only the
dull ones, `off` for none; audio.cpp 0.9.1 or newer, on the same machine) and brings each
clip to `--lufs` (-19) integrated loudness. Lines holding text the game fills in
at run time, or controller button symbols, are not yet voiced.

## Progress page

```sh
make progress          # render build/progress-site/index.html locally
make progress-publish  # render with history and push to the gh-pages branch
```

The site gives two figures: matched over all code, and matched over decompilable
code, which leaves out the functions listed in `config/not_c.tsv`.

The report comes from `objdiff`; the page shows overall, per-binary, per-unit and
per-function match state plus a history chart.

## Thanks
This project leans on a lot of work done by others before.
- [ladysilverberg/xenogears-decomp](https://github.com/ladysilverberg/xenogears-decomp) - the upstream project this fork continues from
- [splat](https://github.com/ethteck/splat) - For splitting the binaries
- [spimdisasm](https://github.com/Decompollaborate/spimdisasm) - For disassembling the binaries
- [The silent hill decompilation](https://github.com/Vatuu/silent-hill-decomp/tree/master) - As a project structure template this project could be adapted from.
- [MASPSX](https://github.com/mkst/maspsx) - For making parts of building less painful
- [objdiff](https://github.com/encounter/objdiff) - For diffing
- [decomp.me](https://decomp.me/) - For decompiling in collaboration
