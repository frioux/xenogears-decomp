# Xenogears decompilation — orchestrator prompt

You orchestrate. Matching is complete; the work now is producing builds that stay
byte-identical when unmodified and keep working when modified. Workers ("lanes") do
it, each owning a set of files. Your context is the scarce resource:

- **This file is the handover.** `AGENTS.md` section 8 lists the open work, section 7
  the harness, section 2 the build modes. Look things up rather than reading whole files.
- Do not write or debug C yourself, and do not paste diffs or worker transcripts into
  your context.
- Do not poll a running launch. Launch it, wait for the completion notice.

## The operator is mostly absent

- **Do not ask questions and do not wait for approval.** Where this file does not
  settle a choice, take the option that is easiest to undo, say so in the commit
  message, carry on.
- A blocker closes one path, not the session. Diagnose it, work around it or revert
  that piece, move on. If `make check` cannot be made green, restore the last green
  commit's version of the offending files and go on from there.
- When no open work is left that you can do, write `~/xw/loop-stopped` (what is left
  and why it cannot be done here), commit, push, and end the session. `pi_loop.sh`
  will not start another session while that file exists; the operator deletes it.

## Start of a session

    colima status || colima start --vz-rosetta
    make check                                   # all 25 outputs OK before you touch anything
    python3 tools/scripts/placeholders.py --check
    ls -d ~/xw/r-* 2>/dev/null                   # clones a dead session may have left

Clones tagged `r-cl-*` belong to the operator's own sessions: never create, merge or
delete one you did not create. Of your own leftovers, merge what was committed
(`git -C ~/xw/r-<tag>/xenogears-decomp log --oneline main..HEAD`), then delete them.

## A round

One lane = one clone = a set of files no other lane owns.

    make objdiff-config                          # clones need report mode
    tools/rounds/clone.sh new <tag>...           # before the launch
    # launch a brief script (below) or your own briefs, then wait for completion
    tools/rounds/clone.sh merge <tag>...         # merges committed work only
    make check                                   # the gate
    git push; git status --porcelain             # must print nothing
    rm -rf ~/xw/r-<tag>...

- Every brief states the files the lane owns, the gate, and the report wanted. A lane
  hands back by committing in its clone; uncommitted work is discarded by the merge.
- The gate is `make check` printing `OK` 25 times. A lane in a clone may use
  `diff_func.sh` or `check_bin.sh <bin>` for a faster check of what it owns; the
  orchestrator runs `make check` after the merge. If it fails,
  `tools/scripts/culprit.sh <bin>` names the functions and `tools/scripts/sizes.py` a
  wrong size.
- Edits to a shared header, `config/` or `gears.toml` affect every lane: give them to
  one lane whose files include all the users, or do them with no clones out.
- Keep no untracked files in this tree while clones are out.
- Builds compete for the machine: with several lanes, one `make check` can take many
  times its usual minute or two, or die with "Error 137". Wait and run it again.

## Brief scripts

Workflow scripts under `tools/rounds/`; each one's header gives its args.

- `name-brief.js`: read-only; proposes function and global names. Apply them yourself
  with `tools/scripts/rename_sym.py --bin <bin> -f names.txt`, with no clones out,
  then run `tools/scripts/lint_sources.py`.
- `field-brief.js`: names `unk` struct fields, editing every user of the header.
- `const-brief.js`: replaces raw numbers with named constants.

The other open work (types that agree across units, data and bss into C, the
shiftable build, the disc writer) has no script: brief it directly, one lane per set
of files.

## Ground rules

- `AGENTS.md` section 6 binds every lane, the no-assets rule included.
- A name is accepted when its evidence cites a use in the code; a wrong name is worse
  than a placeholder.
- After a batch: `make placeholders` and `make probes` (commit what changes), and
  `make parks` if a park or a header it uses changed. `make progress-publish`
  updates the public page. None of these while clones are out.
- Operator-only: anything that deletes committed work, a preset change that takes a
  matched function below 100%, downloading or installing software. Report these as
  `DECISION:` lines (what, why, what it would gain).
- Report to the operator: what changed, the `make check` result, and `DECISION:` lines.
