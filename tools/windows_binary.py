"""Inspect our x64 Windows application before shipping. No external PE tools required."""
from pathlib import Path
import struct
import sys


def properties(path):
    data = path.read_bytes()

    def number(offset, fmt="<I"):
        return struct.unpack_from(fmt, data, offset)[0]

    header = number(60)
    if data[:2] != b"MZ" or data[header:header + 4] != b"PE\0\0" or number(header + 4, "<H") != 0x8664:
        raise ValueError("Expected an x64 Windows executable")
    optional = header + 24
    if number(optional, "<H") != 0x20B:
        raise ValueError("Expected PE32+")
    sections = optional + number(header + 20, "<H")

    def file_offset(rva):
        for i in range(number(header + 6, "<H")):
            base, size, raw = struct.unpack_from("<III", data, sections + 40 * i + 12)
            if base <= rva < base + size:
                return raw + rva - base
        raise ValueError("Invalid PE section offset")

    imports = set()
    for directory, stride, name_offset in [(1, 20, 12), (13, 32, 4)]:
        if directory >= number(optional + 108):
            continue
        address, size = struct.unpack_from("<II", data, optional + 112 + directory * 8)
        if address:
            start = file_offset(address)
            for row in range(start, start + size, stride):
                name = number(row + name_offset)
                if not name:
                    break
                offset = file_offset(name)
                imports.add(data[offset:data.index(b"\0", offset)].decode("ascii").lower())
    return number(optional + 68, "<H"), imports


def check(path):
    subsystem, imports = properties(path)
    errors = []
    if subsystem != 2:
        errors.append(f"expected Windows GUI subsystem 2, found {subsystem}")
    for dll in sorted(imports):
        if dll.startswith(("sdl3", "msvcp", "vcruntime", "concrt", "libgcc_", "libstdc++", "libwinpthread")):
            errors.append("unexpected runtime import " + dll)
    if not imports or "kernel32.dll" not in imports:
        errors.append("invalid import directory")
    if errors:
        raise ValueError(", ".join(errors))
    print("Windows GUI executable passed. Imports:", ", ".join(sorted(imports)))


if __name__ == "__main__":
    check(Path(sys.argv[1]))
