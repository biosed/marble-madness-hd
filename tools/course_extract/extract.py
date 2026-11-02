#!/usr/bin/env python3
"""Unpack course data from the FM Towns Marble Madness data track (private use).

usage: extract.py "Marble Madness (Japan) (Track 01).bin" OUTDIR

Reads the raw MODE1/2352 track, walks the ISO 9660 tree, writes every file to
OUTDIR/raw and every X3-compressed file, decoded, to OUTDIR/dec. No game data is
kept in this repository.

X3 format, from the decoder at file offset 0x7216 in MAIN.EXP:
  "X3", then blocks: big-endian u16 length L. If bit 15 is set, clear it and read
  one byte, the XOR pass count. L == 0 means 0x8000. A block is pairs of literal
  count + literals and zero count until L bytes are produced. A count byte >= 0x80
  extends to ((c & 0x7f) << 8) + next, and 0 then means 0x8000. Each XOR pass does
  buf[i + 1] ^= buf[i] over the block.
"""
import os
import struct
import sys


def x3(data):
    if data[:2] != b"X3":
        raise ValueError("not X3")
    pos = 2
    out = bytearray()
    passes = 0

    def count():
        nonlocal pos
        c = data[pos]
        pos += 1
        if c >= 0x80:
            c = ((c & 0x7F) << 8) + data[pos]
            pos += 1
            if c == 0:
                c = 0x8000
        return c

    while pos < len(data):
        length = (data[pos] << 8) | data[pos + 1]
        pos += 2
        if length & 0x8000:
            length &= 0x7FFF
            passes = data[pos]
            pos += 1
        if length == 0:
            length = 0x8000
        remaining = length
        block = bytearray()
        while remaining > 0:
            c = count()
            remaining -= c
            block += data[pos:pos + c]
            pos += c
            z = count()
            remaining -= z
            block += bytes(z)
        if remaining != 0:
            raise ValueError("block overrun")
        for _ in range(passes):
            for i in range(length - 1):
                block[i + 1] ^= block[i]
        out += block
    return bytes(out)


def iso_files(image, lba, size, prefix=""):
    block = image[lba * 2048:lba * 2048 + size]
    i = 0
    while i < len(block):
        length = block[i]
        if length == 0:
            i = (i // 2048 + 1) * 2048
            continue
        entry = block[i:i + length]
        name = entry[33:33 + entry[32]]
        start = struct.unpack("<I", entry[2:6])[0]
        extent = struct.unpack("<I", entry[10:14])[0]
        if name not in (b"\0", b"\1"):
            text = name.decode("latin1").split(";")[0]
            if entry[25] & 2:
                yield from iso_files(image, start, extent, prefix + text + "_")
            else:
                yield prefix + text, image[start * 2048:start * 2048 + extent]
        i += length


def main():
    track, out = sys.argv[1:3]
    raw = open(track, "rb").read()
    image = b"".join(raw[s * 2352 + 16:s * 2352 + 2064]
                     for s in range(len(raw) // 2352))
    root = image[16 * 2048 + 156:16 * 2048 + 190]
    os.makedirs(out + "/raw", exist_ok=True)
    os.makedirs(out + "/dec", exist_ok=True)
    for name, data in iso_files(image, struct.unpack("<I", root[2:6])[0],
                                struct.unpack("<I", root[10:14])[0]):
        with open(f"{out}/raw/{name}", "wb") as f:
            f.write(data)
        if data[:2] == b"X3":
            with open(f"{out}/dec/{name}", "wb") as f:
                f.write(x3(data))


if __name__ == "__main__":
    main()
