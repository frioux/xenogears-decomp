#!/usr/bin/env python3
"""Differential tests of portable/ against the retail routines (`make portable-test`).

    portable/test/run.py [name ...]   # only the tests whose name contains one of these
    --cases N                         # inputs per entry point (default 300)

Needs build/out (make build); without it the tests are skipped, as CI has no disc.
Each test reports how many of the retail routine's instructions its inputs reached.
"""
import argparse
import random
import sys
import time
from pathlib import Path

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
import harness  # noqa: E402


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("names", nargs="*")
    parser.add_argument("--cases", type=int, default=300)
    args = parser.parse_args()
    if not harness.Image.present():
        print("portable tests skipped: no build/out (run `make build` first)")
        return 0

    import tests  # noqa: E402  (registers the tests)
    runner = harness.Harness()
    images = {}
    failures = 0
    for test in tests.TESTS:
        if args.names and not any(n in test.name for n in args.names):
            continue
        image = images.setdefault(test.overlay, harness.Image(test.overlay))
        runner.executed.clear()
        start = time.time()
        total = 0
        error = None
        for label, run_case in test.variants(image):
            for seed in range(args.cases):
                rng = random.Random(f"{test.name}/{label}/{seed}")
                try:
                    run_case(runner, image, rng)
                except Exception as exception:  # report which input, then go on
                    error = f"{label} seed {seed}: {type(exception).__name__}: {exception}"
                    break
                total += 1
            if error:
                break
        if error:
            failures += 1
            print(f"FAIL {test.name}: {error}")
            continue
        missed = []
        for first, last in test.ranges(image):
            missed += [a for a in range(first, last, 4)
                       if a not in runner.executed and image.ram[a & 0x1FFFFF:][:4] != bytes(4)]
        note = f", unreached: {' '.join(f'{a:#x}' for a in missed[:6])}{' ...' if len(missed) > 6 else ''}" \
            if missed else ""
        size = sum(last - first for first, last in test.ranges(image)) // 4
        print(f"ok   {test.name}: {total} cases, {size - len(missed)}/{size} instructions"
              f" ({time.time() - start:.1f} s){note}")
    print(f"{failures} failed" if failures else "all portable tests passed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
