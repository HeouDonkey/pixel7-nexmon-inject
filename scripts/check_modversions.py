#!/usr/bin/env python3
"""Verify that every symbol a kernel module imports carries the CRC of the kernel's
Module.symvers (CONFIG_MODVERSIONS). Also refuses imports from other modules.

    check_modversions.py <module.ko> <Module.symvers> [readelf]

Exit status 0 when all imported symbols match, 1 otherwise.
"""
import re
import subprocess
import struct
import sys


def readelf_sections(path, readelf):
    out = subprocess.run([readelf, "-S", "-W", path], capture_output=True, text=True, check=True).stdout
    secs = {}
    for line in out.splitlines():
        m = re.match(r"\s*\[\s*\d+\]\s+(\S+)\s+\S+\s+([0-9a-f]+)\s+([0-9a-f]+)\s+([0-9a-f]+)", line)
        if m:
            secs[m.group(1)] = (int(m.group(2), 16), int(m.group(3), 16), int(m.group(4), 16))
    return secs


def module_versions(path, readelf):
    secs = readelf_sections(path, readelf)
    if "__versions" not in secs:
        return None
    addr, off, size = secs["__versions"]
    with open(path, "rb") as f:
        f.seek(off)
        data = f.read(size)
    out = {}
    for i in range(0, len(data) - 63, 64):
        crc, = struct.unpack_from("<Q", data, i)
        name = data[i + 8:i + 64].split(b"\0", 1)[0].decode()
        if crc or name:
            out[name] = crc
    return out


def load_symvers(path):
    syms = {}
    with open(path) as f:
        for line in f:
            parts = line.split()
            if len(parts) >= 3 and parts[0].startswith("0x"):
                syms.setdefault(parts[1], (int(parts[0], 16), parts[2]))
    return syms


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    ko, symvers_path = sys.argv[1], sys.argv[2]
    readelf = sys.argv[3] if len(sys.argv) > 3 else "readelf"
    versions = module_versions(ko, readelf)
    if versions is None:
        print("error: %s has no __versions section (built without CONFIG_MODVERSIONS)" % ko)
        return 1
    symvers = load_symvers(symvers_path)
    bad = 0
    for name, crc in sorted(versions.items()):
        if name == "module_layout":
            ref = symvers.get(name)
            if ref is None:
                print("error: module_layout missing from Module.symvers")
                bad += 1
            elif ref[0] != crc:
                print("MISMATCH module_layout: module 0x%08x kernel 0x%08x" % (crc, ref[0]))
                bad += 1
            continue
        if name not in symvers:
            print("MISSING  %-40s (not exported by the kernel)" % name)
            bad += 1
            continue
        kcrc, origin = symvers[name]
        if origin != "vmlinux":
            print("NON-VMLINUX %-38s exported by %s" % (name, origin))
            bad += 1
        elif kcrc != crc:
            print("MISMATCH %-40s module 0x%08x kernel 0x%08x" % (name, crc, kcrc))
            bad += 1
    print("%d imported symbols checked against %s: %s" % (
        len(versions), symvers_path, "all CRCs match vmlinux" if not bad else "%d problems" % bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
