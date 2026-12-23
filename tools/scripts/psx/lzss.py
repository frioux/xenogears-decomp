import struct

def decompress(in_file, out_file):
    comp_size = len(in_file.read())
    in_file.seek(0)
    decomp_size = struct.unpack("<I", in_file.read(4))[0]

    while out_file.tell() < decomp_size:
        ctl_byte = int.from_bytes(in_file.read(1), "little")
        ctl_bit = ctl_byte & 1
        for i in range(8):
            if in_file.tell() >= comp_size:
                return

            ctl_byte = ctl_byte >> 1

            if ctl_bit == 0:
                out_file.write(in_file.read(1))
            else:
                v1 = int.from_bytes(in_file.read(1), "little")
                v0 = int.from_bytes(in_file.read(1), "little")
                offset = ((v0 & 0xF) << 8) | v1
                length = (v0 >> 4) + 3

                of_cur = out_file.tell()
                readback = out_file.tell() - offset

                for i in range(length):
                    out_file.seek(readback + i)
                    tmp = out_file.read(1)
                    out_file.seek(of_cur + i)
                    out_file.write(tmp)
            ctl_bit = ctl_byte & 1


# Format limits (src/slus_006.64/util/LZSSDecompress.s): a back-reference holds a
# 12-bit offset (0 would copy the output onto itself) and a length of 3 to 18.
MIN_MATCH = 3
MAX_MATCH = 18
MAX_OFFSET = 0xFFF
MAX_CHAIN = 1024


def _longest_matches(data):
    """For each position, (length, offset) of its longest back-reference, or (0, 0)."""
    size = len(data)
    head = {}
    previous = [-1] * size
    matches = [(0, 0)] * size
    for i in range(size - MIN_MATCH + 1):
        key = data[i:i + MIN_MATCH]
        candidate = head.get(key, -1)
        previous[i] = candidate
        head[key] = i
        limit = min(MAX_MATCH, size - i)
        best = offset = 0
        chain = MAX_CHAIN
        while candidate >= 0 and i - candidate <= MAX_OFFSET and chain:
            # a longer match has to agree at the byte that ended the best one
            if data[candidate + best] == data[i + best]:
                length = 0
                while length < limit and data[candidate + length] == data[i + length]:
                    length += 1
                if length > best:
                    best, offset = length, i - candidate
                    if best == limit:
                        break
            candidate = previous[candidate]
            chain -= 1
        if best >= MIN_MATCH:
            matches[i] = (best, offset)
    return matches


def _parse(data):
    """The cheapest [(length, offset)] covering data; length 1 is a literal."""
    size = len(data)
    matches = _longest_matches(data)
    cost = [0] * (size + 1)  # in bits: a flag bit plus one or two bytes per item
    step = [1] * size
    for i in range(size - 1, -1, -1):
        cost[i] = 9 + cost[i + 1]
        for length in range(MIN_MATCH, matches[i][0] + 1):
            if 17 + cost[i + length] <= cost[i]:
                cost[i] = 17 + cost[i + length]
                step[i] = length
    items = []
    i = 0
    while i < size:
        items.append((step[i], matches[i][1] if step[i] > 1 else 0))
        i += step[i]
    return items


def _fill_last_group(items):
    """Split back-references until there is a multiple of eight items, or None.

    The decompressor runs all eight items of a group and only then compares the
    output with the stated size, so a partly used last group would run off the end.
    """
    need = -len(items) % 8
    if not need:
        return items
    # cheapest (bytes, [(item index, items added)]) for each count of added items mod 8
    best = {0: (0, [])}
    for index, (length, _) in enumerate(items):
        if length == 1:
            continue
        # k literals and a shorter match add k items; all literals add length - 1
        options = [(k, k) for k in range(1, length - MIN_MATCH + 1)]
        options.append((length - 1, length - 2))
        for residue, (spent, splits) in list(best.items()):
            for added, extra in options:
                new = (residue + added) % 8
                if new not in best or spent + extra < best[new][0]:
                    best[new] = (spent + extra, splits + [(index, added)])
        if need in best and best[need][0] <= need:
            break
    if need not in best:
        return None
    result = list(items)
    for index, added in sorted(best[need][1], reverse=True):
        length, offset = result[index]
        if added == length - 1:
            result[index:index + 1] = [(1, 0)] * length
        else:
            result[index:index + 1] = [(1, 0)] * added + [(length - added, offset)]
    return result


def compress(data, pad=False):
    """Pack data into the stream LZSSDecompress (and decompress above) reads.

    Data with (almost) no repeats and a length that is not a multiple of eight
    cannot end on a group boundary. That raises ValueError, unless pad is set: then
    up to seven zero bytes are appended to the data, and the stated size covers them.
    """
    data = bytes(data)
    for padding in range(8 if pad else 1):
        padded = data + bytes(padding)
        items = _fill_last_group(_parse(padded))
        if items is not None:
            break
    else:
        raise ValueError(f'{len(data)} bytes with too few repeats cannot fill the last LZSS group')

    out = bytearray(struct.pack("<I", len(padded)))
    position = 0
    for group in range(0, len(items), 8):
        flags_at = len(out)
        out.append(0)
        for bit, (length, offset) in enumerate(items[group:group + 8]):
            if length == 1:
                out.append(padded[position])
            else:
                out[flags_at] |= 1 << bit
                out.append(offset & 0xFF)
                out.append((length - MIN_MATCH) << 4 | offset >> 8)
            position += length
    return bytes(out)
