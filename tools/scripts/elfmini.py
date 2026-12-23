"""Just enough of little-endian ELF32 for the link scripts: sections, symbols, relocations."""
import pathlib
import struct

SHT_PROGBITS, SHT_SYMTAB, SHT_NOBITS, SHT_REL = 1, 2, 8, 9
SHF_ALLOC, SHF_EXECINSTR = 2, 4
SHN_UNDEF, SHN_ABS, SHN_COMMON = 0, 0xFFF1, 0xFFF2


class Elf:
    def __init__(self, path):
        data = pathlib.Path(path).read_bytes()
        if data[:6] != b"\x7fELF\x01\x01":
            raise ValueError(f"{path}: not a little-endian ELF32 file")
        self.data = data
        shoff = struct.unpack_from("<I", data, 0x20)[0]
        entsize, count, strndx = struct.unpack_from("<HHH", data, 0x2E)
        keys = ("name", "type", "flags", "addr", "offset", "size", "link", "info", "align", "entsize")
        self.sections = [dict(zip(keys, struct.unpack_from("<10I", data, shoff + i * entsize))) for i in range(count)]
        names = self.sections[strndx]
        for s in self.sections:
            s["name"] = self._string(names, s["name"])
        # (name, value, size, info, section index), in symbol table order
        self.symbols = []
        for table in self.sections:
            if table["type"] != SHT_SYMTAB:
                continue
            strings = self.sections[table["link"]]
            for off in range(table["offset"], table["offset"] + table["size"], 16):
                name, value, size, info, _, shndx = struct.unpack_from("<IIIBBH", data, off)
                self.symbols.append((self._string(strings, name), value, size, info, shndx))

    def _string(self, table, offset):
        start = table["offset"] + offset
        return self.data[start:self.data.index(b"\0", start)].decode("latin-1")

    def contents(self, section):
        if section["type"] == SHT_NOBITS:
            return bytes(section["size"])
        return self.data[section["offset"]:section["offset"] + section["size"]]

    def relocations(self, index):
        """{offset: (type, symbol name)} of the REL section that applies to section `index`."""
        out = {}
        for rel in self.sections:
            if rel["type"] != SHT_REL or rel["info"] != index:
                continue
            for off in range(rel["offset"], rel["offset"] + rel["size"], 8):
                where, info = struct.unpack_from("<II", self.data, off)
                name, _, _, _, shndx = self.symbols[info >> 8]
                if not name and shndx < len(self.sections):
                    name = self.sections[shndx]["name"]
                out[where] = (info & 0xFF, name)
        return out

    def defined_globals(self):
        return {n for n, _, _, info, shndx in self.symbols if n and info >> 4 and shndx != SHN_UNDEF}

    def undefined(self):
        return {n for n, _, _, info, shndx in self.symbols if n and info >> 4 and shndx == SHN_UNDEF}

    def values(self):
        """{name: value} of the defined symbols; a global wins over a local of the same name."""
        out = {}
        for n, value, _, info, shndx in self.symbols:
            if n and shndx != SHN_UNDEF and (info >> 4 or n not in out):
                out[n] = value
        return out
