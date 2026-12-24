# CLAUDE.md

Read `AGENTS.md` first; it is the full runbook (environment, build modes, the
match loop, conventions, presets, hard rules). This file only adds what is
specific to Claude Code sessions on this machine.

## Session start

```sh
colima status || colima start --vz-rosetta     # Docker for the Linux-only compilers
make objdiff-config                            # ~20 s, puts the tree in report mode for diffing
python3 tools/scripts/placeholders.py          # where names are still owed
```

If `disc/SLUS_006.64` is missing, the disc archives are on the Desktop
(`Xenogears (USA) (Disc 1).7z`); extract with `7zz` into `disc/disc1/` and run
`make extract`.

## Inner loop

Matching is complete; this is how a function stays matching when it is edited.

1. Change the C.
2. `tools/scripts/diff_func.sh <unit> <Func>` until it prints `MATCH` (or `RELOC-ONLY`
   and `tools/scripts/check_bin.sh <bin>` prints `OK`).
3. Put new names in `config/symbol_addrs.<bin>.txt` and declarations in `include/`.
4. After a batch: `make check` (all 25 `OK`), then commit. While iterating,
   `make check CACHE=1` gives the same verdict in under half the time. If parks changed,
   `make parks` and commit `reports/parks.tsv`. `make check` leaves
   the tree in matching mode, so run `make objdiff-config` again before diffing.

## Orchestration

Fan work out by file set (no two workers share a file) on
`lunaroute/deepseek-4.1-flash-background`, which is the pi-subagents
`subagents.defaultModel`; the round scripts put two workers at a time on the
foreground `lunaroute/deepseek-4.1-flash` (never name an `anthropic/*` or other non-lunaroute model:
those route through OpenRouter and fail with a 402). Workers only run `ninja` and
`diff_func.sh`, never `make build|check|objdiff-config|parks`. The
orchestrator integrates, runs `make check`, commits, and runs
`make progress-publish`. Do not use git worktrees in this repo; the build writes
to fixed paths (`build/`, `asm/`, `expected/`) and `gears` locates the project by
the directory name `xenogears-decomp`.

## Known sharp edges

- The bundled Linux `tools/objdiff/objdiff` (3.0.0-beta.5) generates reports
  fine but its `diff -o -` JSON output is empty. `tools/objdiff/objdiff-cli` is a
  native macOS build of objdiff 3.8.3 (gitignored, ad-hoc signed by hand);
  `diff_func.sh` uses it for the match percentage and objdump for the text diff.
  Direct use: `tools/objdiff/objdiff-cli diff -1 expected/asm/<unit>.s.o -2 build/src/<unit>.c.o -o - --format json <Func>`.
- Under qemu (colima without Rosetta) `mips-linux-gnu-as` segfaults randomly
  with `-j6`. Rosetta fixes it.
- `ninja` rebuilds a unit when a header changes, but not when an `ASM_SOURCE` `.s`
  it includes does; `diff_func.sh` always recompiles its unit.
- Object layout follows the C file: `INCLUDE_ASM` lines must stay in address order,
  and converting a tiny function whose original has trailing padding shifts every
  later symbol. Both cases link fine but fail `make check`.
- splat reads any `word:` in a comment of a symbol file as an attribute (`// slot 0: flags`) and
  aborts; what the build then reports is a missing `linker/<bin>.ld`.
- `make build` and `make objdiff-config` each start with a clean and take 20-60 s.
  Everything incremental goes through `ninja` inside the container
  (`make shell`, or `diff_func.sh` which does it for you).
