# Xenogears Decompilation
[![Progress]][progress site]

[Progress]: https://frioux.github.io/xenogears-decomp/badge.svg
[progress site]: https://frioux.github.io/xenogears-decomp/

A matching decompilation of Xenogears for the PlayStation. The project targets
the US release (SLUS 006.64) and its code overlays, with the intention to target
other releases later. Matching is complete: every function is C or, where the
original was assembly too, assembly source. The open work is names and constants,
types that agree across units, moving data and bss into C, a relocatable
(shiftable) build, and a disc writer.

Progress is tracked per binary, unit and function at
<https://frioux.github.io/xenogears-decomp/>.

<img src="https://i.imgur.com/FfAa7QA.png" />

## Contributing

Read [AGENTS.md](AGENTS.md). It is the runbook for both people and LLM agents:
environment, the build modes, the match-diff-verify loop, conventions, compiler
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

`make boot-test DISC=<disc 1 .bin>` writes an image from the relinked (`make shiftable`) build and
boots it headless in [PCSX-Redux](https://github.com/grumpycoders/pcsx-redux)
(`~/Applications/PCSX-Redux.app`, or `$PCSX_REDUX`). `PAD=slus_006.64=0x1000` moves everything
behind the executable's code first; `PAD=field=0x1000` does the same inside an overlay.

| `BOOT=` | What runs | What it shows |
|---|---|---|
| (unset) | 1800 frames with no input | the executable, `movie` and `movie_player` load |
| `field` | from power-on with a blank memory card, by the pad alone: title menu, New Game, narration, the scripted gear battle, Fei's room, the field menu | also `field`, `menu` and `battle`, reached as a player reaches them |
| `full` | `field`, then one run per other game state, entered from Fei's room through the retail kernel menu | that each of those binaries loads and starts; weaker evidence, because a test write gets the game to the kernel menu |

At each stage the binaries expected in RAM are compared, read-only part only, at their load
addresses; a CPU exception, the game's error screen, a stage not reached or a bad access
reported by the emulator fails the run. `tools/scripts/boot_test.py` can be run by itself on any
image, and `--keep DIR` saves RAM dumps, screenshots and the emulator's log (all game data: keep
them under `build/`, never commit them). Nothing has been run on hardware.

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
