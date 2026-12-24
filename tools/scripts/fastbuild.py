#!/usr/bin/env python3
"""The two slow steps of a build, faster (in the build container; the Makefile runs it).

    tools/scripts/fastbuild.py gears <gears> matching|report
    tools/scripts/fastbuild.py compile            (instead of `ninja`: the compile cache)

`gears` runs splat for the 25 binaries in parallel, each with the command gears itself
would use, then runs gears with a `python3` on its PATH that does nothing, so gears only
writes build.ninja from the split output. A splat that fails fails the step. It also adds a
depfile to build.ninja's cpp rule, so that a later `ninja` rebuilds a unit whose header
changed.

`compile` runs build.ninja's edges, the commands as ninja prints them (`ninja -t compdb`),
and takes the output of cc1, maspsx and as from a cache when the same command has been
run on the same input before. The cache is shared by every clone (XENO_CACHE, ~/xw/cache/build
on the host). cpp, ld, objcopy and everything that checks the outputs always run.

An entry's key holds all that the output depends on: the command line (flags and paths), the
input file, the tool (the cc1 binary; maspsx's sources; the container's installed packages,
as and its libraries) and, for maspsx and as, every file the input names in `.include` or
`.incbin`, however deep, in each directory the assembler would look in. An input with such a
directive that cannot be read here is not cached. An entry is stored only if the key is still
the same after the tool has run (nothing was edited underneath it) and carries a hash of its
content, checked on the way out. `make check` without CACHE=1 never reads the cache.
"""
import hashlib
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile
import time
import tomllib
from concurrent.futures import ThreadPoolExecutor

ROOT = pathlib.Path(__file__).resolve().parents[2]
JOBS = os.cpu_count() or 4
CACHE_MAX = int(os.environ.get("XENO_CACHE_MAX", 2 * 1024**3))
# The assembler looks for an included file here: the working directory, then each -I.
SEARCH = ("", "include/", "build/")
DIRECTIVE = re.compile(rb"\.(?:include|incbin)\b")
NAMED = re.compile(rb"\.(?:include|incbin)[ \t]+\"([^\"\\\n]+)\"")


def fail(message):
    sys.exit("fastbuild: " + message)


# ---------------------------------------------------------------- splat and gears


def binaries():
    """The names gears splits, in its order. gears.toml's inline tables span lines, which
    tomllib rejects, so only its [compilation] table is parsed."""
    text = (ROOT / "gears.toml").read_text()
    table = re.search(r"^\[compilation\]\n(.*?)(?=^\[)", text, re.M | re.S)
    compilation = tomllib.loads(table[1])
    return [compilation["binary"], *compilation["overlays"]]


def split(name):
    return subprocess.run(
        [sys.executable, "-m", "splat", "split", "--disassemble-all",
         "--make-full-disasm-for-code", "config/%s.yaml" % name],
        stdin=subprocess.DEVNULL, capture_output=True,
    )


def gears(binary, mode):
    (ROOT / "linker").mkdir(exist_ok=True)
    names = binaries()
    with ThreadPoolExecutor(min(JOBS, 6)) as pool:
        for name, result in zip(names, pool.map(split, names)):
            sys.stdout.buffer.write(result.stdout)
            sys.stdout.buffer.write(result.stderr)
            sys.stdout.flush()
            if result.returncode:
                pool.shutdown(cancel_futures=True)
                fail("splat failed on %s (status %d)" % (name, result.returncode))
    with tempfile.TemporaryDirectory() as shim:
        os.symlink("/bin/true", os.path.join(shim, "python3"))
        env = dict(os.environ, PATH=shim + os.pathsep + os.environ["PATH"])
        subprocess.run([binary, mode], env=env, stdin=subprocess.DEVNULL, check=True)
    add_depfiles()


def add_depfiles():
    ninja = ROOT / "build.ninja"
    text, count = re.subn(
        r"^(rule cpp\n  command = .*?) -o \$out \$in$",
        r"\1 -o $out -MT $out -MF $out.d $in\n  depfile = $out.d",
        ninja.read_text(), flags=re.M)
    if count != 1:
        fail("build.ninja has no cpp rule of the expected shape")
    ninja.write_text(text)


# ---------------------------------------------------------------- the compile cache


def digest(data):
    return hashlib.sha256(data).hexdigest()


class Files:
    """Content hashes, read once per stage."""

    def __init__(self):
        self.seen = {}

    def read(self, path):
        """(hash, content) of a file, or (None, None) if there is none."""
        if path not in self.seen:
            try:
                with open(path, "rb") as f:
                    data = f.read()
                self.seen[path] = (digest(data), data)
            except (FileNotFoundError, NotADirectoryError, IsADirectoryError):
                self.seen[path] = (None, None)
        return self.seen[path]

    def includes(self, path):
        """[(candidate path, hash or None)] for all that `path` includes; None if unreadable."""
        found, todo, done = [], [path], set()
        while todo:
            data = self.read(todo.pop())[1]
            if data is None or not DIRECTIVE.search(data):
                continue
            names = NAMED.findall(data)
            # Every directive must be one whose file name we could read.
            if len(names) != len(DIRECTIVE.findall(data)):
                return None
            for name in names:
                for directory in SEARCH:
                    candidate = os.path.join(directory, os.fsdecode(name))
                    if candidate in done:
                        continue
                    done.add(candidate)
                    sha = self.read(candidate)[0]
                    found.append((candidate, sha))
                    if sha:
                        todo.append(candidate)
        return sorted(found, key=lambda pair: pair[0])


def image_fingerprint():
    """Whatever in the container could change what as or maspsx write."""
    paths = ["/var/lib/dpkg/status", shutil.which("mips-linux-gnu-as"), sys.executable,
             *map(str, pathlib.Path("/usr/lib/x86_64-linux-gnu").glob("lib*-mips*.so"))]
    return digest(json.dumps([sys.version, [digest(pathlib.Path(p).read_bytes()) for p in sorted(paths)]]).encode())


def tool_fingerprints():
    maspsx = sorted((ROOT / "tools/maspsx").rglob("*.py"))
    image = image_fingerprint()
    return {
        "as": image,
        "maspsx": digest(json.dumps([image, [(str(p.relative_to(ROOT)), digest(p.read_bytes())) for p in maspsx]]).encode()),
        "cc": image,
    }


def key_of(rule, edge, fingerprint, files):
    command = edge["command"]
    tool = [fingerprint]
    if rule == "cc":
        tool.append(files.read(command.split()[0])[0])
    source = files.read(edge["file"])[0]
    included = [] if rule == "cc" else files.includes(edge["file"])
    if source is None or included is None or None in tool:
        return None
    return digest(json.dumps([rule, command, tool, source, included]).encode())


class Cache:
    def __init__(self, root):
        self.root = pathlib.Path(root)

    def path(self, key):
        return self.root / key[:2] / key

    def get(self, key, out):
        path = self.path(key)
        try:
            blob = path.read_bytes()
        except OSError:
            return False
        if len(blob) < 32 or hashlib.sha256(blob[32:]).digest() != blob[:32]:
            return False
        with open(out, "wb") as f:
            f.write(blob[32:])
        try:
            os.utime(path)
        except OSError:
            pass
        return True

    def put(self, key, out):
        with open(out, "rb") as f:
            data = f.read()
        path = self.path(key)
        try:
            path.parent.mkdir(parents=True, exist_ok=True)
            fd, tmp = tempfile.mkstemp(dir=path.parent, prefix="tmp.")
            with os.fdopen(fd, "wb") as f:
                f.write(hashlib.sha256(data).digest() + data)
            os.replace(tmp, path)
        except OSError as e:
            print("fastbuild: cache not written: %s" % e, file=sys.stderr)

    def prune(self):
        """At most hourly: drop the least recently used entries past CACHE_MAX."""
        marker = self.root / "pruned"
        try:
            if time.time() - marker.stat().st_mtime < 3600:
                return
        except OSError:
            pass
        try:
            self.root.mkdir(parents=True, exist_ok=True)
            marker.touch()
        except OSError:
            return
        entries = []
        for path in self.root.glob("??/*"):
            try:
                st = path.stat()
                if path.name.startswith("tmp.") and time.time() - st.st_mtime > 3600:
                    path.unlink()
                else:
                    entries.append((st.st_mtime, st.st_size, path))
            except OSError:
                pass
        total = sum(size for _, size, _ in entries)
        if total <= CACHE_MAX:
            return
        for _, size, path in sorted(entries):
            path.unlink(missing_ok=True)
            total -= size
            if total <= CACHE_MAX * 3 // 4:
                break


def execute(command):
    """A command as ninja would run it: (status, output). Its stdin must be empty, as under
    ninja: maspsx assembles whatever it finds there instead of its input file, and waits for
    as long as an open pipe (`docker run -i`) says nothing."""
    result = subprocess.run(command, shell=True, stdin=subprocess.DEVNULL,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    return result.returncode, result.stdout


def edges(rule):
    out = subprocess.run(["ninja", "-t", "compdb", rule], capture_output=True, check=True, cwd=ROOT)
    return json.loads(out.stdout)


def compile_all():
    os.chdir(ROOT)
    cache = Cache(os.environ.get("XENO_CACHE") or pathlib.Path.home() / "xw/cache/build")
    fingerprints = tool_fingerprints()
    graph = {rule: edges(rule) for rule in ("as", "cpp", "cc", "maspsx", "ld", "elf")}
    listed = sum(len(v) for v in graph.values())
    known = len(re.findall(r"^build ", (ROOT / "build.ninja").read_text(), re.M))
    if listed != known:
        fail("build.ninja has %d edges, %d of them under rules this knows" % (known, listed))
    hits = misses = 0

    # Each stage reads only sources and what earlier stages wrote.
    with ThreadPoolExecutor(JOBS) as pool:
        for stage in (("as", "cpp"), ("cc",), ("maspsx",), ("ld",), ("elf",)):
            files = Files()

            def run(job):
                rule, edge = job
                out = edge["output"]
                os.makedirs(os.path.dirname(out), exist_ok=True)
                key = key_of(rule, edge, fingerprints[rule], files) if rule in fingerprints else None
                if key and cache.get(key, out):
                    return job, None, True
                status, output = execute(edge["command"])
                if key and not status and key_of(rule, edge, fingerprints[rule], Files()) == key:
                    cache.put(key, out)
                return job, (status, output), False

            jobs = [(rule, edge) for rule in stage for edge in graph[rule]]
            failed = False
            for (rule, edge), result, hit in pool.map(run, jobs):
                if rule in fingerprints:
                    hits, misses = hits + hit, misses + (not hit)
                if result is None:
                    continue
                status, output = result
                if output or status:
                    print(edge["command"])
                    sys.stdout.flush()
                    sys.stdout.buffer.write(output)
                    sys.stdout.buffer.flush()
                if status:
                    print("FAILED: %s (status %d)" % (edge["output"], status))
                    failed = True
            if failed:
                fail("build stopped")
    print("fastbuild: %d outputs from the cache, %d compiled" % (hits, misses))
    cache.prune()


if __name__ == "__main__":
    if sys.argv[1:2] == ["gears"] and len(sys.argv) == 4:
        os.chdir(ROOT)
        gears(sys.argv[2], sys.argv[3])
    elif sys.argv[1:] == ["compile"]:
        compile_all()
    else:
        sys.exit(__doc__)
