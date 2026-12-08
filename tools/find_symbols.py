"""Finds where functions are inside a soh.exe, using the soh.pdb of that same build.

    python find_symbols.py <soh.exe> <soh.pdb> <part of a name> [more parts...]

Prints the two numbers that identify the build and, for each public symbol whose decorated name contains one of the
parts, its address inside the executable (RVA), the decorated name and its first bytes. A part starting with "="
must match the whole name (for C functions such as =CVarSave).
"""
import struct
import sys

S_PUB32 = 0x110E


class Exe:
    def __init__(self, path):
        with open(path, "rb") as handle:
            self.data = handle.read()
        pe = struct.unpack_from("<I", self.data, 0x3C)[0]
        self.time_date_stamp = struct.unpack_from("<I", self.data, pe + 8)[0]
        self.size_of_image = struct.unpack_from("<I", self.data, pe + 24 + 56)[0]
        count = struct.unpack_from("<H", self.data, pe + 6)[0]
        start = pe + 24 + struct.unpack_from("<H", self.data, pe + 20)[0]
        # (virtual size, address, raw size, raw offset)
        self.sections = [struct.unpack_from("<IIII", self.data, start + 40 * i + 8) for i in range(count)]

    def bytes_at(self, rva, count):
        for size, address, _, offset in self.sections:
            if address <= rva < address + size:
                return self.data[offset + rva - address:offset + rva - address + count]
        return b""


def public_symbols(pdb_path, exe):
    """Yields (rva, decorated name) from a PDB 7 file."""
    with open(pdb_path, "rb") as handle:
        data = handle.read()
    if not data.startswith(b"Microsoft C/C++ MSF 7.00"):
        raise SystemExit("not a PDB 7 file: " + pdb_path)
    block, _, _, directory_bytes, _, map_block = struct.unpack_from("<IIIIII", data, 32)

    def join(blocks, size):
        return b"".join(data[b * block:(b + 1) * block] for b in blocks)[:size]

    count = (directory_bytes + block - 1) // block
    directory = join(struct.unpack_from(f"<{count}I", data, map_block * block), directory_bytes)
    streams = struct.unpack_from("<I", directory, 0)[0]
    sizes = struct.unpack_from(f"<{streams}I", directory, 4)
    offset, table = 4 + 4 * streams, []
    for size in sizes:
        size = 0 if size == 0xFFFFFFFF else size
        blocks = (size + block - 1) // block
        table.append((struct.unpack_from(f"<{blocks}I", directory, offset), size))
        offset += 4 * blocks

    symbol_stream = struct.unpack_from("<H", join(*table[3]), 20)[0]  # named in the DBI stream
    records = join(*table[symbol_stream])
    position = 0
    while position + 4 <= len(records):
        length, kind = struct.unpack_from("<HH", records, position)
        if length < 2:
            break
        if kind == S_PUB32:
            _, where, segment = struct.unpack_from("<IIH", records, position + 4)
            if 0 < segment <= len(exe.sections):
                end = records.index(b"\0", position + 14)
                yield exe.sections[segment - 1][1] + where, records[position + 14:end].decode("utf-8", "replace")
        position += 2 + length


def main():
    if len(sys.argv) < 4:
        raise SystemExit(__doc__)
    exe = Exe(sys.argv[1])
    print("time_date_stamp 0x%08Xu  size_of_image 0x%08Xu" % (exe.time_date_stamp, exe.size_of_image))
    symbols = list(public_symbols(sys.argv[2], exe))
    for part in sys.argv[3:]:
        found = [(rva, name) for rva, name in symbols
                 if (name == part[1:] if part.startswith("=") else part in name)]
        print("\n%s: %d found" % (part, len(found)))
        for rva, name in sorted(found)[:40]:
            print("  0x%08Xu  %s" % (rva, name[:140]))
            print("              %s" % exe.bytes_at(rva, 16).hex(" "))


if __name__ == "__main__":
    main()
