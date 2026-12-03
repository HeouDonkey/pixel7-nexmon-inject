#!/usr/bin/env python3
"""Generate an NXP1 zlib-XOR firmware diff patch from stock and patched fw_bcmdhd.bin."""

import hashlib
import pathlib
import struct
import sys
import zlib


def main() -> int:
    if len(sys.argv) != 4:
        print(f"Usage: {sys.argv[0]} <stock_fw> <patched_fw> <out.nxp>", file=sys.stderr)
        return 1

    stock_path = pathlib.Path(sys.argv[1])
    patched_path = pathlib.Path(sys.argv[2])
    out_path = pathlib.Path(sys.argv[3])

    stock = stock_path.read_bytes()
    patched = patched_path.read_bytes()

    if not stock or len(stock) != len(patched):
        print(
            f"error: firmware size mismatch ({len(stock)} vs {len(patched)})",
            file=sys.stderr,
        )
        return 1

    stock_sha = hashlib.sha256(stock).digest()
    patched_sha = hashlib.sha256(patched).digest()
    xor_diff = bytes(a ^ b for a, b in zip(stock, patched))
    zdata = zlib.compress(xor_diff, 9)

    header = (
        b"NXP1"
        + struct.pack("<I", len(stock))
        + stock_sha
        + patched_sha
        + struct.pack("<I", len(zdata))
    )
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_bytes(header + zdata)

    print(f"stock   : {stock_path} ({len(stock)} bytes, sha256 {stock_sha.hex()})")
    print(f"patched : {patched_path} ({len(patched)} bytes, sha256 {patched_sha.hex()})")
    print(f"patch   : {out_path} ({len(header) + len(zdata)} bytes, zlen={len(zdata)})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
