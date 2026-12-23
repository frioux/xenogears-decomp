"""EDC and ECC of a raw CD-ROM XA Mode 2 Form 1 sector (ECMA-130, annex A).

A raw sector is 2352 bytes: 12 sync, 3 address (BCD minute, second, frame), 1 mode,
8 subheader, 2048 data, 4 EDC, 172 P parity, 104 Q parity. In Form 1 the EDC covers
the subheader and the data, and the parity covers everything from the address on,
with the address and mode read as zero.
"""

SECTOR_SIZE = 2352
DATA_SIZE = 2048
SUBHEADER = slice(16, 24)
DATA = slice(24, 24 + DATA_SIZE)
SYNC = b'\x00' + b'\xff' * 10 + b'\x00'

# Submode bits of the subheader (byte 2 and its copy, byte 6).
SUBMODE_FORM2 = 0x20

_ECC_F = [((i << 1) ^ (0x11D if i & 0x80 else 0)) & 0xFF for i in range(256)]
_ECC_B = [0] * 256
for _i in range(256):
    _ECC_B[_i ^ _ECC_F[_i]] = _i

_EDC = []
for _i in range(256):
    _v = _i
    for _ in range(8):
        _v = (_v >> 1) ^ (0xD8018001 if _v & 1 else 0)
    _EDC.append(_v)


def _edc(data):
    value = 0
    for byte in data:
        value = (value >> 8) ^ _EDC[(value ^ byte) & 0xFF]
    return value


def _indices(majors, minors, major_step, minor_step):
    size = majors * minors
    return [[((major >> 1) * major_step + (major & 1) + minor * minor_step) % size
             for minor in range(minors)] for major in range(majors)]


_P = _indices(86, 24, 2, 86)
_Q = _indices(52, 43, 86, 88)


def _parity(block, table):
    first = bytearray(len(table))
    second = bytearray(len(table))
    for major, indices in enumerate(table):
        a = b = 0
        for index in indices:
            byte = block[index]
            a = _ECC_F[a ^ byte]
            b ^= byte
        a = _ECC_B[_ECC_F[a] ^ b]
        first[major] = a
        second[major] = a ^ b
    return first + second


def address(lba):
    """The 3-byte BCD address of a sector: logical block 0 is at 00:02:00."""
    frames = lba + 150
    minute, rest = divmod(frames, 75 * 60)
    second, frame = divmod(rest, 75)
    if minute > 99:
        raise ValueError(f'sector {lba} is beyond minute 99')
    return bytes(((v // 10) << 4) | (v % 10) for v in (minute, second, frame))


def form1_sector(lba, subheader, data):
    """A complete raw sector. subheader is all 8 bytes, data exactly 2048."""
    assert len(subheader) == 8 and len(data) == DATA_SIZE
    assert not subheader[2] & SUBMODE_FORM2, 'not a Form 1 sector'
    body = bytes(subheader) + bytes(data)
    body += _edc(body).to_bytes(4, 'little')
    block = bytes(4) + body
    block += _parity(block, _P)
    block += _parity(block, _Q)
    return SYNC + address(lba) + b'\x02' + block[4:]
