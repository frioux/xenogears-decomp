#!/usr/bin/env python3
"""Write a disc image holding the built binaries: a copy of an original image with
build/out/* put where the game keeps them.

    python3 tools/scripts/build_disc.py <original.bin> [-o OUTPUT] [--built DIR]
    python3 tools/scripts/build_disc.py <original.bin> --verify IMAGE

How the disc is laid out (src/slus_006.64/system/libarchive.c): ISO9660 lists only
the executable and SYSTEM.CNF. The game reaches every file through a table of
7-byte entries (3-byte sector, 4-byte size, negative for a directory) at sector
0x18, which the executable also carries inside itself (g_BuiltinArchiveTable, the
copy used at boot; the disc's is read on a disc change). Both are patched when a
file moves or changes size.

Every table entry whose content is one of the built binaries is replaced, so all
the copies change together; some are stored LZSS-compressed. An unchanged binary
keeps its original sectors, so a matching build gives the original image byte for
byte. A changed one is rewritten in place when it fits in the sectors up to the
next file, and otherwise appended after the last file (the trailing blank sectors
move up and the ISO9660 volume grows). The game seeks to each file from its table
entry (ArchiveReadFile, and ArchiveCdReadyReadQueuedFile reseeks when the next
queued file is not the next sector), so the order on the disc does not matter to
it. --no-relocate fails instead.

Disc 2 is detected from the image. Its executable is the built SLUS_006.64 carrying
the table and header of disc 2's own executable.
"""

import argparse
import hashlib
import io
import os
import shutil
import struct
import subprocess
import sys
import tempfile

from cdrom import ecc
from cdrom.cdxa import CdromXa
from cdrom.fs import DirectoryRecord, VolumeDescriptor
from psx import lzss
from psx.overlay import OverlayExtractor, parse_yaml

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SECTOR = ecc.SECTOR_SIZE
DATA = ecc.DATA_SIZE

PVD_SECTOR = 16
ID_SECTOR = 0x17
TABLE_SECTOR = 0x18
TABLE_SECTORS = 0x10
ENTRY_SIZE = 7

EXE_NAME = 'slus_006.64'  # the build's name for the executable, whichever disc
# File offsets in the executable (2048-byte PS-X EXE header, loaded at 0x80010000)
BUILTIN_TABLE = 0x800 + 4  # g_BuiltinArchiveTable, 0x80010004
BUILTIN_HEADER = 0x800 + 0x8004  # g_BuiltinArchiveHeader, 0x80018004
BUILTIN_HEADER_SIZE = 0x7A

SUB_DATA = bytes((0, 0, 0x08, 0)) * 2
SUB_LAST = bytes((0, 0, 0x89, 0)) * 2  # data, end of record, end of file


class DiscError(Exception):
    pass


def sectors(size):
    return (size + DATA - 1) // DATA


class Image:
    """A raw MODE2/2352 image, read by sector."""

    def __init__(self, path):
        self.path = path
        self.handle = open(path, 'rb')
        size = os.fstat(self.handle.fileno()).st_size
        if size % SECTOR:
            raise DiscError(f'{path}: not a raw 2352-byte-per-sector image')
        self.sector_count = size // SECTOR

    def raw(self, lba):
        self.handle.seek(lba * SECTOR)
        sector = self.handle.read(SECTOR)
        if len(sector) != SECTOR or sector[:12] != ecc.SYNC or sector[15] != 2:
            raise DiscError(f'{self.path}: sector {lba} is not a Mode 2 sector')
        return sector

    def data(self, lba, count=1):
        return b''.join(self.raw(lba + i)[ecc.DATA] for i in range(count))

    def close(self):
        self.handle.close()


class Disc:
    """The file table, the ISO9660 entry of the executable, and the file contents."""

    def __init__(self, path):
        self.image = Image(path)
        ident = self.image.data(ID_SECTOR)[:14]
        if ident[:2] != b'DS' or ident[4:] != b'_XENOGEARS':
            raise DiscError(f'{path}: no Xenogears disc id at sector {ID_SECTOR:#x}')
        self.number = int(ident[2:4])
        self.table = self.image.data(TABLE_SECTOR, TABLE_SECTORS)
        self.entries = []
        for i in range(len(self.table) // ENTRY_SIZE):
            raw = self.table[i * ENTRY_SIZE:(i + 1) * ENTRY_SIZE]
            lba = int.from_bytes(raw[:3], 'little')
            if lba == 0xFFFFFF:
                break
            self.entries.append((lba, struct.unpack('<i', raw[3:])[0]))

        pvd = VolumeDescriptor(self.image.data(PVD_SECTOR))
        if pvd.standard_identifier != b'CD001':
            raise DiscError(f'{path}: not an ISO9660 image')
        self.volume_size = pvd.vol_space_size
        self.exe_record = self._find_exe_record(pvd.root_dir_record)

    def _find_exe_record(self, root):
        """(sector, offset) of the root directory record of SLUS_*."""
        for lba in range(root.data_logical_block_num,
                         root.data_logical_block_num + sectors(root.data_size)):
            data = self.image.data(lba)
            pos = 0
            while pos < DATA and data[pos]:
                record = DirectoryRecord(data[pos:pos + data[pos]])
                if record.name.startswith(b'SLUS'):
                    self.exe_lba = record.data_logical_block_num
                    self.exe_size = record.data_size
                    return lba, pos
                pos += data[pos]
        raise DiscError(f'{self.image.path}: no SLUS file in the root directory')

    def content(self, index):
        """The entry's sectors, as many as its size needs."""
        lba, size = self.entries[index]
        return self.image.data(lba, sectors(size))

    def capacity(self, index):
        """Sectors from the entry's first up to the next file's."""
        lba = self.entries[index][0]
        later = [other for other, size in self.entries if size > 0 and other > lba]
        return min(later, default=self.data_end()) - lba

    def data_end(self):
        """First sector past the last file."""
        return max(lba + sectors(size) for lba, size in self.entries if size > 0)


def unpack(stored):
    out = io.BytesIO()
    lzss.decompress(io.BytesIO(stored), out)
    return out.getvalue()


class Binary:
    """One entry of the table that holds a built binary."""

    def __init__(self, name, index, compressed, original):
        self.name = name
        self.index = index
        self.compressed = compressed
        self.original = original  # uncompressed, without sector padding

    def __str__(self):
        stored = 'compressed' if self.compressed else 'stored'
        return f'{self.name} (entry {self.index}, {stored})'


def find_binaries(disc, overlays_yaml):
    """Every table entry holding one of the binaries of overlays.yaml or the executable."""
    with CdromXa(disc.image.path) as cd:
        extractor = OverlayExtractor(cd)
        primaries = [(ovl.name, extractor.entry_index(ovl), ovl.compressed)
                     for ovl in parse_yaml(overlays_yaml)]

    exe_entries = [i for i, (lba, size) in enumerate(disc.entries)
                   if lba == disc.exe_lba and size > 0]
    if len(exe_entries) != 1 or disc.entries[exe_entries[0]][1] != disc.exe_size:
        raise DiscError('the table entry of the executable disagrees with its ISO9660 record')
    primaries.append((EXE_NAME, exe_entries[0], False))

    originals = {}
    for name, index, compressed in primaries:
        content = disc.content(index)
        originals[name] = unpack(content) if compressed else content[:disc.entries[index][1]]

    by_length = {}
    for name, content in originals.items():
        by_length.setdefault(len(content), []).append(name)
    first_words = {struct.pack('<I', length): length for length in by_length}

    found = []
    for index, (lba, size) in enumerate(disc.entries):
        if size < 4:
            continue
        matches = []
        if size in by_length:
            stored = disc.content(index)[:size]
            matches += [(n, False) for n in by_length[size] if originals[n] == stored]
        length = first_words.get(disc.image.data(lba)[:4])
        if length is not None and size < length:
            unpacked = unpack(disc.content(index))
            matches += [(n, True) for n in by_length[length] if originals[n] == unpacked]
        if len(matches) > 1:
            raise DiscError(f'entry {index} is both {matches[0][0]} and {matches[1][0]}')
        for name, compressed in matches:
            found.append(Binary(name, index, compressed, originals[name]))

    for name, index, _ in primaries:
        if not any(b.name == name and b.index == index for b in found):
            raise DiscError(f'{name}: entry {index} was not recognised')
    return found


def read_built(built_dir, binaries):
    built = {}
    for name in sorted({b.name for b in binaries}):
        path = os.path.join(built_dir, name)
        if not os.path.exists(path):
            raise DiscError(f'{path} is missing: run `make build` first')
        with open(path, 'rb') as fh:
            built[name] = fh.read()
    return built


def is_unchanged(binary, built):
    """Whether the build equals the original, sector padding aside."""
    if binary.compressed:
        return built == binary.original
    padded = sectors(len(binary.original)) * DATA
    return (len(built) in (len(binary.original), padded)
            and built.ljust(padded, b'\0') == binary.original.ljust(padded, b'\0'))


def stored_bytes(binary, built):
    """What to store for a changed binary."""
    if binary.compressed:
        try:
            return lzss.compress(built)
        except ValueError as err:
            raise DiscError(f'{binary}: {err}') from err
    size = len(binary.original)
    # The build pads to whole sectors; keep the entry's size if nothing grew past it.
    if len(built) == sectors(size) * DATA and not any(built[size:]):
        return built[:size]
    return built


def disc_executable(disc, binaries, built_exe):
    """The built executable carrying this disc's table and header."""
    original = next(b.original for b in binaries if b.name == EXE_NAME)
    if (built_exe[:8] != b'PS-X EXE' or len(built_exe) % DATA
            or built_exe[BUILTIN_TABLE:BUILTIN_TABLE + 3] != b'\x29\0\0'
            or built_exe[BUILTIN_HEADER + 0x78:BUILTIN_HEADER + 0x7A] != b'\x01\0'):
        raise DiscError(f'built {EXE_NAME}: not a PS-X EXE with the file table at file offset '
                        f'{BUILTIN_TABLE:#x} and its header at {BUILTIN_HEADER:#x}')
    exe = bytearray(built_exe)
    for start, size in ((BUILTIN_TABLE, TABLE_SECTORS * DATA),
                        (BUILTIN_HEADER, BUILTIN_HEADER_SIZE)):
        theirs = original[start:start + size]
        if disc.number == 1 and exe[start:start + size] != theirs:
            raise DiscError(f'built {EXE_NAME}: its built-in file table or header differs from '
                            'the original; this tool derives them from the image')
        exe[start:start + size] = theirs
    return exe


class Plan:
    """New places and sizes for the changed entries, and the executable to match."""

    def __init__(self, disc, binaries, built, relocate):
        self.changes = []  # (binary, lba, capacity, data, relocated)
        self.append_at = disc.data_end()
        exe = disc_executable(disc, binaries, built[EXE_NAME])
        others = []
        for binary in binaries:
            if binary.name != EXE_NAME and not is_unchanged(binary, built[binary.name]):
                others.append((binary, stored_bytes(binary, built[binary.name])))
        exe_binary = next(b for b in binaries if b.name == EXE_NAME)
        exe_changed = bytes(exe) != exe_binary.original
        overflows = []
        moved_or_resized = False
        for binary, data in others + [(exe_binary, exe)]:
            is_exe = binary is exe_binary
            if is_exe and not (exe_changed or moved_or_resized):
                continue
            lba, size = disc.entries[binary.index]
            capacity = disc.capacity(binary.index)
            need = sectors(len(data))
            relocated = need > capacity
            if relocated:
                if not relocate:
                    overflows.append(f'{binary} overflows its {capacity} sectors by '
                                     f'{need - capacity} ({len(data)} bytes)')
                lba, capacity = self.append_at, need
                self.append_at += need
            moved_or_resized |= relocated or len(data) != size
            self.changes.append((binary, lba, capacity, data, relocated))
        if overflows:
            raise DiscError('\n'.join(overflows))

        self.table = bytearray(disc.table)
        for binary, lba, _, data, _ in self.changes:
            entry = lba.to_bytes(3, 'little') + struct.pack('<i', len(data))
            at = binary.index * ENTRY_SIZE
            if entry != disc.table[at:at + ENTRY_SIZE]:
                self.table[at:at + ENTRY_SIZE] = entry
                exe[BUILTIN_TABLE + at:BUILTIN_TABLE + at + ENTRY_SIZE] = entry


class Writer:
    """Rewrites Form 1 sectors of an image that starts as a copy of the original."""

    def __init__(self, path, original):
        self.original = original
        self.handle = open(path, 'r+b')

    def put(self, lba, data, subheader=None):
        """Write one sector; subheader defaults to the original sector's."""
        data = bytes(data).ljust(DATA, b'\0')
        if subheader is None:
            old = self.original.raw(lba)
            if old[ecc.DATA] == data:
                return
            subheader = old[ecc.SUBHEADER]
            if subheader[2] & ecc.SUBMODE_FORM2:
                raise DiscError(f'sector {lba} is a Form 2 sector')
        self.handle.seek(lba * SECTOR)
        self.handle.write(ecc.form1_sector(lba, subheader, data))

    def append(self, start, files, end):
        """Put new files at start, the first blank sector, and move the blanks past them."""
        blanks = [self.original.raw(lba) for lba in range(start, self.original.sector_count)]
        if any(any(sector[16:]) for sector in blanks):
            raise DiscError(f'sectors from {start} on are not blank; cannot append there')
        for lba, data in files:
            count = sectors(len(data))
            for i in range(count):
                self.put(lba + i, data[i * DATA:(i + 1) * DATA],
                         SUB_LAST if i == count - 1 else SUB_DATA)
        for i, sector in enumerate(blanks):
            self.handle.seek((end + i) * SECTOR)
            self.handle.write(sector[:12] + ecc.address(end + i) + sector[15:])

    def close(self):
        self.handle.close()


def apply_plan(writer, disc, plan):
    for binary, lba, capacity, data, relocated in plan.changes:
        if not relocated:
            for i in range(capacity):
                writer.put(lba + i, data[i * DATA:(i + 1) * DATA])
        if binary.name == EXE_NAME:
            record_lba, pos = disc.exe_record
            record = bytearray(disc.image.data(record_lba))
            record[pos + 2:pos + 18] = (struct.pack('<I', lba) + struct.pack('>I', lba)
                                        + struct.pack('<I', len(data)) + struct.pack('>I', len(data)))
            writer.put(record_lba, record)
    for i in range(TABLE_SECTORS):
        writer.put(TABLE_SECTOR + i, plan.table[i * DATA:(i + 1) * DATA])

    start = disc.data_end()
    if plan.append_at > start:
        added = plan.append_at - start
        files = [(lba, data) for _, lba, _, data, relocated in plan.changes if relocated]
        writer.append(start, files, plan.append_at)
        pvd = bytearray(disc.image.data(PVD_SECTOR))
        volume = disc.volume_size + added
        pvd[80:88] = struct.pack('<I', volume) + struct.pack('>I', volume)
        writer.put(PVD_SECTOR, pvd)


def sha1(path):
    digest = hashlib.sha1()
    with open(path, 'rb') as fh:
        for block in iter(lambda: fh.read(1 << 22), b''):
            digest.update(block)
    return digest.hexdigest()


def copy_image(source, target):
    if os.path.exists(target):
        os.remove(target)
    # a copy-on-write clone where the filesystem has one
    if sys.platform == 'darwin' and subprocess.run(['cp', '-c', source, target],
                                                   stderr=subprocess.DEVNULL).returncode == 0:
        os.chmod(target, 0o644)
        return
    shutil.copyfile(source, target)


def build(original, output, built_dir, overlays_yaml, relocate=True, log=print):
    disc = Disc(original)
    if os.path.exists(output) and os.path.samefile(original, output):
        raise DiscError('the output is the original image')
    binaries = find_binaries(disc, overlays_yaml)
    built = read_built(built_dir, binaries)
    log(f'disc {disc.number}: {len(built)} built binaries in {len(binaries)} table entries, '
        f'{sum(b.compressed for b in binaries)} of them compressed')
    plan = Plan(disc, binaries, built, relocate)

    os.makedirs(os.path.dirname(os.path.abspath(output)), exist_ok=True)
    partial = output + '.partial'
    copy_image(original, partial)
    writer = Writer(partial, disc.image)
    try:
        apply_plan(writer, disc, plan)
    finally:
        writer.close()
    os.replace(partial, output)
    with open(os.path.splitext(output)[0] + '.cue', 'w') as fh:
        fh.write(f'FILE "{os.path.basename(output)}" BINARY\n'
                 '  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n')

    for binary, lba, _, data, relocated in plan.changes:
        old = disc.entries[binary.index]
        where = f'moved from sector {old[0]} to {lba}' if relocated else f'in place at {lba}'
        log(f'  {binary}: {old[1]} -> {len(data)} bytes, {where}')

    ours, theirs = sha1(output), sha1(original)
    if ours == theirs:
        log(f'{output}: byte-identical to the original (sha1 {ours})')
    elif not plan.changes:
        raise DiscError(f'{output}: nothing changed, yet it differs from the original')
    else:
        log(f'{output}: entries changed: {len(plan.changes)} (sha1 {ours}, original {theirs})')
    disc.image.close()


def differing_sectors(original, image):
    """Sector numbers of image that differ from original, including any appended."""
    chunk = 512
    with open(original.path, 'rb') as a, open(image.path, 'rb') as b:
        lba = 0
        while True:
            theirs, ours = a.read(chunk * SECTOR), b.read(chunk * SECTOR)
            if not ours:
                return
            if ours != theirs:
                for i in range(len(ours) // SECTOR):
                    part = slice(i * SECTOR, (i + 1) * SECTOR)
                    if ours[part] != theirs[part]:
                        yield lba + i
            lba += chunk


def check_sector(image, lba):
    """Whether a rewritten sector has the right address and, if Form 1, EDC and ECC."""
    sector = image.raw(lba)
    if sector[12:15] != ecc.address(lba):
        return False
    if not any(sector[16:]):  # blank sector past the last file
        return True
    return ecc.form1_sector(lba, sector[ecc.SUBHEADER], sector[ecc.DATA]) == sector


def verify(original, path, built_dir, overlays_yaml, log=print):
    """Check that image holds what is in built_dir and is otherwise the original."""
    disc, new = Disc(original), Disc(path)
    binaries = find_binaries(disc, overlays_yaml)
    built = read_built(built_dir, binaries)
    built[EXE_NAME] = bytes(disc_executable(disc, binaries, built[EXE_NAME]))
    problems = []

    # The table: only entries of built binaries may differ, and the executable's
    # built-in copy must have followed it.
    mapped = {b.index for b in binaries}
    exe_binary = next(b for b in binaries if b.name == EXE_NAME)
    exe = new.image.data(new.exe_lba, sectors(new.exe_size))[:new.exe_size]
    if new.entries[exe_binary.index] != (new.exe_lba, new.exe_size):
        problems.append('the executable: ISO9660 record and table entry disagree')
    expected = bytearray(built[EXE_NAME])
    for i, entry in enumerate(new.entries):
        at = i * ENTRY_SIZE
        if entry != disc.entries[i]:
            if i not in mapped:
                problems.append(f'entry {i} changed but holds no built binary')
            expected[BUILTIN_TABLE + at:BUILTIN_TABLE + at + ENTRY_SIZE] = new.table[at:at + ENTRY_SIZE]
    built[EXE_NAME] = bytes(expected)
    if len(new.entries) != len(disc.entries):
        problems.append('the table has a different number of entries')

    # Every copy, read through the new image's own table.
    for binary in binaries:
        want = built[binary.name]
        size = new.entries[binary.index][1]
        content = new.content(binary.index)
        got = unpack(content) if binary.compressed else content[:size]
        if binary.compressed:
            ok = got == want
        else:
            ok = got.ljust(len(want), b'\0') == want.ljust(len(got), b'\0')
        if not ok:
            problems.append(f'{binary}: differs from the build')
    if exe != built[EXE_NAME]:
        problems.append('the executable named by ISO9660 differs from the build')

    # And each binary once more through the extractor itself.
    scratch = os.path.join(ROOT, 'build', 'disc')
    os.makedirs(scratch, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=scratch) as out, CdromXa(path) as cd:
        extractor = OverlayExtractor(cd)
        for overlay in parse_yaml(overlays_yaml):
            extractor.extract(overlay, out)
            with open(os.path.join(out, overlay.name), 'rb') as fh:
                got = fh.read()
            want = built[overlay.name]
            if got.ljust(len(want), b'\0') != want.ljust(len(got), b'\0'):
                problems.append(f'{overlay.name}: extracted file differs from the build')

    count = 0
    for lba in differing_sectors(disc.image, new.image):
        count += 1
        if not check_sector(new.image, lba):
            problems.append(f'sector {lba}: bad address, EDC or ECC')
    if new.volume_size != new.image.sector_count:
        problems.append(f'volume size {new.volume_size} != {new.image.sector_count} sectors')

    if problems:
        raise DiscError('\n'.join(problems))
    log(f'{path}: {len(built)} binaries in {len(binaries)} entries match {built_dir}; '
        f'{count} rewritten sectors have good EDC/ECC')


def default_original(number):
    directory = os.path.join(ROOT, 'disc', f'disc{number}')
    for base, _, names in sorted(os.walk(directory)):
        for name in sorted(names):
            if name.endswith('.bin'):
                return os.path.join(base, name)
    raise DiscError(f'no .bin under {directory}: name the original image')


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    parser.add_argument('original', nargs='?',
                        help='original .bin (default: the first under disc/disc<N>/)')
    parser.add_argument('--disc', type=int, choices=(1, 2),
                        help='which disc: picks the default original and is checked against it')
    parser.add_argument('-o', '--output', help='default: build/disc/<name of the original>')
    parser.add_argument('--built', default=os.path.join(ROOT, 'build', 'out'))
    parser.add_argument('--overlays',
                        default=os.path.join(os.path.dirname(os.path.abspath(__file__)), 'overlays.yaml'))
    parser.add_argument('--no-relocate', action='store_true',
                        help='fail when a file no longer fits where it is')
    parser.add_argument('--verify', metavar='IMAGE', help='check IMAGE instead of writing one')
    args = parser.parse_args()

    try:
        original = args.original or default_original(args.disc or 1)
        if args.disc:
            disc = Disc(original)
            disc.image.close()
            if disc.number != args.disc:
                raise DiscError(f'{original} is disc {disc.number}, not disc {args.disc}')
        if args.verify:
            verify(original, args.verify, args.built, args.overlays)
        else:
            output = args.output or os.path.join(ROOT, 'build', 'disc', os.path.basename(original))
            build(original, output, args.built, args.overlays, relocate=not args.no_relocate)
    except (DiscError, OSError, ValueError) as err:
        print(f'build_disc: {err}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
