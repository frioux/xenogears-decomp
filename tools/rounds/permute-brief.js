// Apply round: port decomp-permuter results onto parked bodies. One worker = one clone = one .c file.
// args: { workers: [{ tree, file, unit, binary, overlay, funcs, extra? }] }
// `tools/rounds/permute_sweep.py --report --briefs` prints this shape with everything but `tree` filled in.
const HEADER = (w) => `You are a worker on a PS1 matching decompilation (Xenogears, US). YOUR TREE: ${w.tree} - your own private copy of the repo; work only there. Read AGENTS.md sections 3, 4 and 6 plus CLAUDE.md 'Known sharp edges' in it before you start.

PLAUSIBLE SOURCE ONLY (AGENTS.md section 6). The permuter writes whatever scores, and much of it no programmer would: nested do { } while (0), a do-while(0) that only raises a variable's register priority, identical if/else arms, dead stores, volatile reads of ordinary memory, -(-x). A byte match that needs one of these is NOT a match. Read such an edit as a clue to what the compiler needs (more references to a variable, a deeper loop, a barrier) and look for the natural source that supplies it; if you find none, keep the function parked with its best plausible body and put the probe in the park note as a lead.

YOU OWN EXACTLY ONE FILE: ${w.file} (unit path for tooling: ${w.unit}). Do not edit any other .c file, gears.toml, config/ or tools/.

THE JOB (not a normal matching round - do not start stubs that are not on your list)
Each function below is an INCLUDE_ASM stub with a parked C body next to it (the #else branch of an #ifndef NON_MATCHING block, with a note above it saying what differs). A search tool, decomp-permuter, has already made thousands of small random edits to each of those bodies, compiling every one with this unit's real compiler, and kept the edit that came closest to the original assembly. Your job is to port that edit into the source and gate it.

${w.funcs}

Each line is: function, ZERO or BETTER, the permuter's score for the parked body (base) and for its best candidate (best; 0 = identical, lower is closer), and the path of a unified diff.
- The diff is between the PREPROCESSED parked body and the PREPROCESSED candidate, so macros and constants appear expanded ('((void *) 0)' for NULL, numbers for enum names) and the line numbers are meaningless. Read it for WHAT changed: usually a new temporary ('new_var'), a reordered declaration or statement, a changed integer type, a swapped operand, a split or merged expression. The candidate's whole preprocessed file is next to it with the same name and a .c suffix; search it for the function name if the diff alone is unclear.
- Port the SAME change to the parked body by hand. Do not paste preprocessed text into the source: keep the unit's macros, names and struct types.

STEPS, per function
1. Run: tools/scripts/diff_func.sh ${w.unit} <Func> || true   (one command per tool call; ~5 s; left = original, right = yours; the trailing || true matters). It compiles the parked body as it stands.
2. Apply the edit inside the park's #else branch and run it again.
3. ZERO: you should now see a line starting MATCH:, which means identical once relocations are applied (objdiff may still read 99.x% for a D_ global reached as base+offset). RELOC-ONLY is not yet a match: only check_bin.sh decides. If it is neither, you ported the edit inexactly: compare against the candidate .c again before trying anything else.
4. Once it matches, check every edit against the plausible source rule above and make the body read like source: give 'new_var' a real name and type, and try removing each permuter edit that looks gratuitous ONE AT A TIME, re-running the diff after each. Then make it live (python3 tools/scripts/park.py unpark ${w.file} <Func>, functions in address order), diff once more, and commit (git add -A && git commit -m "match <Func> via permuter").
5. BETTER: port the edit and check that the objdiff percentage went up. Then let the permuter continue from your improved body - it reads the function straight from your file, parked or live:
     tools/scripts/permute.sh ${w.unit} <Func> --minutes 4 -j 2
   It prints 'RESULT PERMUTER_ZERO|PERMUTER_BETTER|PERMUTER_NONE ... base=N best=M' and the diff of its best candidate. Port, re-diff, repeat at most three times per function while the score keeps falling (gains compound: each run starts from the last improvement). Between runs, look at what the remaining diff IS and fix by hand whatever is plainly a wrong type, a missing local or a wrong operand order; the permuter is good at allocator ties and bad at structure.
- **The permuter's score is not the judge: diff_func.sh is.** A candidate that scored 20 (down from 25) once measured 13 points WORSE under objdiff, because the edit moved a lui/addiu pair above a load. After every port, run diff_func.sh before keeping it, and keep the change only if the percentage went up.
6. Not matched when you stop: leave the best plausible body parked and replace its note -
     python3 tools/scripts/park.py repark ${w.file} <Func> --note "<the one thing that still differs, what was tried, any probe as a lead>"
   keeping what the old note said.

RULES
- NEVER run docker kill / docker rm or otherwise touch containers: the build container image is shared with every other worker on this host. If a build wedges, wait and re-run.
- Never run make (any target) except one 'make objdiff-config' if diff_func.sh says the tree is not in report mode. Never run bare ninja.
- No inline assembly, no #pragma, no per-function flags. char is unsigned.
- Do not change the signature of a function that is already matched, and do not re-split an opaque field in a shared header under include/ (index it in your .c instead).
- A park's score is recorded by make parks in reports/parks.tsv; do not write percentages in notes as its status, and do not edit that file.
- A unit whose stubs reference a jtbl_ symbol (grep -l jtbl asm/${w.binary}/nonmatchings/<unit dir>/*.s): a C switch there can show 100% and still break the link. Only check_bin.sh decides; if it fails after you converted such a function, re-park it and say JTBL.
- You are killed at 30 minutes. Commit after every match; plan to be in the final gate by minute 22.
${w.extra || ""}
MANDATORY FINAL GATE, before your report - run both in your tree and paste their output:
1. python3 tools/scripts/lint_sources.py -q        (must print nothing)
2. tools/scripts/check_bin.sh ${w.overlay}          (must print OK; ~35 s, rebuilds in matching mode. 'Error 137' or a hang is memory contention from other workers: wait 2 minutes and run it once more. If it prints a mismatch, tools/scripts/culprit.sh ${w.overlay} names the functions whose bytes differ - re-park the ones you touched.)

NAMES: for every function you matched, propose a real name in the report and do NOT rename anything in your tree: 'NAME func_800XXXXX NewName - evidence', PascalCase with the area prefix the unit's named functions use, naming what the body demonstrably does (a callee, a global, a field), never a guess.

FINAL REPORT (the only thing I can see): one line per function - 'MATCH <name> <pct>', 'IMPROVED <name> <old pct> -> <new pct> (permuter score <n>)' or 'FAIL <name> - one-line reason' - then the NAME lines, the two gate outputs, and anything a later agent should know. No diffs, no code.`;

const KEY = (w, i) => "p" + i + "_" + w.unit.replace(/\//g, "-");
// Rolling launch. Every entry of args.workers is a lane, so workers.length is the concurrency
// and args.queue is the backlog: when a lane's worker ends (done, failed or timed out), the
// lane starts the next queue entry at once (same shape as a worker, its own clone and its own
// file), foreground and background lanes alike. The first `fg` lanes (default 2; the plan
// allows two foreground agents at a time) run on FG_MODEL, the rest on the subagent default,
// the -background model; `fg: 0` makes every lane background. A worker's optional `model`
// (e.g. "lunaroute/glm-5.3-background") overrides its lane's model. runs.run has no thinking
// option (the docs say `thinking` is ignored on dispatch); a level rides on the model id as a
// ":high" suffix, so put it in the worker's `model`. A failed or timed-out worker comes back as
// {key, ok: false, error}; its lane carries on.
const FG_MODEL = "lunaroute/deepseek-4.1-flash";
const queue = [...(args.queue || [])];
const first = [...args.workers];
const fg = args.fg ?? 2;
while (first.length < fg && queue.length) first.push(queue.shift());
let launched = 0;
const launch = (w, model) => {
  const key = KEY(w, launched++);
  const m = w.model || model;
  return runs.run(key, { agent: "worker", task: HEADER(w), cwd: w.tree, ...(w.minutes ? { maxRuntimeMs: w.minutes * 60000 } : {}), ...(m ? { model: m } : {}) })
    .then((r) => r, (e) => ({ key, ok: false, error: String((e && e.message) || e) }));
};
const lane = (w, model) => launch(w, model).then((r) => (queue.length ? lane(queue.shift(), model).then((rest) => [r, ...rest]) : [r]));
return Promise.all(first.map((w, i) => lane(w, i < fg ? FG_MODEL : undefined))).then((lanes) => lanes.flat());
