"""The registry of differential tests. A module of this package calls test() for each
routine; run.py runs every case of every entry point."""


class Test:
    def __init__(self, name, variants, functions, overlay):
        self.name = name
        self.variants = variants    # image -> [(label, run_case(harness, image, rng))]
        self.functions = functions  # retail symbols whose instructions are counted
        self.overlay = overlay

    def ranges(self, image):
        """(start, end) of each retail function: up to the next symbol that names one."""
        starts = sorted({v for n, v in image.symbols.items() if not n.startswith((".", "D_", "L")) and v})
        out = []
        for function in self.functions:
            first = image.symbols[function]
            out.append((first, next(a for a in starts if a > first)))
        return out


TESTS = []


def test(name, variants, functions=None, overlay=None):
    TESTS.append(Test(name, variants, functions or [name], overlay))


from . import battling, memory, model, world_map  # noqa: E402,F401
