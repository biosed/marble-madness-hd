#!/usr/bin/env python3
"""Compare decoded terrain tables with explicit local playfield/RAM dumps."""

from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import arcade_terrain as T


def read_bytes(path: str | Path, label: str, minimum: int) -> bytes:
    source = Path(path)
    try:
        data = source.read_bytes()
    except OSError as error:
        raise ValueError(f"cannot read {label} {source}: {error}") from error
    if len(data) < minimum:
        raise ValueError(
            f"{label} {source} is too short: {len(data)} bytes (need at least {minimum})"
        )
    return data


def be16(data: bytes, offset: int) -> int:
    return struct.unpack(">H", data[offset : offset + 2])[0]


def verify(
    image_path: str | Path,
    playfield_path: str | Path,
    ram_path: str | Path,
    level: int,
    dynamic_words: int | None = None,
) -> dict:
    img = T.Image(image_path)
    lvl = T.build_level(img, level)
    playfield = read_bytes(playfield_path, "playfield dump", 0x4000)
    ram = read_bytes(
        ram_path,
        "RAM dump",
        max(0x65E, 0x478 + 2 * lvl.header.row_count),
    )
    row_offsets = [
        be16(ram, 0x478 + 2 * index) for index in range(lvl.header.row_count)
    ]
    table_count = (lvl.header.row_count + 1) // 2
    packed_offsets = [
        be16(img.b, 0x1EB3A + 2 * index) for index in range(table_count)
    ]
    mismatches = []
    total = 0
    for pair, offset in enumerate(packed_offsets):
        if offset + 54 > len(playfield):
            raise ValueError(
                f"playfield dump ends before packed row pair {pair} at 0x{offset:04X}"
            )
        for slot in range(44):
            row = 2 * pair + (1 if slot >= 22 else 0)
            column = slot if slot < 22 else slot - 22
            if slot == 43 or row >= len(lvl.indices):
                continue
            total += 1
            byte_offset = img.b[0x1ED0A + slot]
            shift = img.b[0x1ED0A + 0x2C + slot]
            packed_at = offset + byte_offset - 2
            if packed_at < 0 or packed_at + 4 > len(playfield):
                raise ValueError(
                    f"playfield dump lacks sampler word for row {row}, column {column}"
                )
            packed = struct.unpack(">I", playfield[packed_at : packed_at + 4])[0]
            actual = ((packed >> shift) & 0x7FE) >> 1
            expected = lvl.indices[row][column]
            if actual != expected:
                mismatches.append((row, column, actual, expected))

    referenced = T.referenced_dynamic_word_indices(lvl)
    required_words = max(referenced, default=-1) + 1
    capture_words = required_words if dynamic_words is None else dynamic_words
    if capture_words < required_words:
        raise ValueError(
            f"--dynamic-words {capture_words} cannot cover referenced word index "
            f"{required_words - 1}; use at least {required_words}"
        )
    dynamic_end = 0x76E + 2 * capture_words
    if dynamic_end > len(ram):
        raise ValueError(
            f"RAM dump has {len(ram)} bytes but {capture_words} dynamic words need "
            f"bytes through 0x{dynamic_end - 1:X}"
        )
    captured = [be16(ram, 0x76E + 2 * index) for index in range(capture_words)]
    known_before_capture = dict(lvl.dynamic)
    known_mismatches = [
        (byte_index // 2, expected, captured[byte_index // 2])
        for byte_index, expected in sorted(known_before_capture.items())
        if byte_index // 2 < len(captured) and captured[byte_index // 2] != expected
    ]
    T.set_dynamic_words(img, lvl, captured, f"RAM_dump_{capture_words}_words")
    ram_level = be16(ram, 0x394)
    header_pointer = struct.unpack(">I", ram[0x474:0x478])[0]
    setup_pointer = struct.unpack(">I", ram[0x65A:0x65E])[0]
    return {
        "row_offset_match": row_offsets == lvl.row_offsets,
        "row_count": len(row_offsets),
        "index_cells": total,
        "index_mismatches": mismatches,
        "dynamic_referenced_word_indices": referenced,
        "dynamic_capture_words": capture_words,
        "dynamic_known_baseline_mismatches": known_mismatches,
        "dynamic_unresolved_after_capture": [
            index // 2 for index in sorted(lvl.unresolved_dynamic_indices)
        ],
        "ram_level": ram_level,
        "header_pointer": header_pointer,
        "setup_pointer": setup_pointer,
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--image", required=True, help="assembled 68010 image")
    parser.add_argument("--playfield", required=True, help="local playfield RAM dump")
    parser.add_argument("--ram", required=True, help="local main RAM dump")
    parser.add_argument("--level", required=True, type=int, choices=range(len(T.LEVEL_NAMES)))
    parser.add_argument(
        "--dynamic-words",
        type=int,
        help="runtime table words to capture (default: span required by encoded codes)",
    )
    args = parser.parse_args(argv)
    if args.dynamic_words is not None and args.dynamic_words < 0:
        parser.error("--dynamic-words must be non-negative")
    try:
        result = verify(
            args.image,
            args.playfield,
            args.ram,
            args.level,
            args.dynamic_words,
        )
    except (ValueError, IndexError, struct.error) as error:
        parser.error(f"verification input/decode failed: {error}")
    print("row_offset_match", result["row_offset_match"], "rows", result["row_count"])
    print(
        "index_cells",
        result["index_cells"],
        "mismatch",
        len(result["index_mismatches"]),
    )
    for row, column, actual, expected in result["index_mismatches"][:25]:
        print(f" r={row} c={column} ram={actual} decoded={expected}")
    print(
        "dynamic_capture_words",
        result["dynamic_capture_words"],
        "referenced",
        result["dynamic_referenced_word_indices"],
        "known_baseline_mismatch",
        result["dynamic_known_baseline_mismatches"][:20],
        "unresolved_after_capture",
        result["dynamic_unresolved_after_capture"],
    )
    print(
        "level ram",
        result["ram_level"],
        "header ptr %08X" % result["header_pointer"],
        "0x40065A %08X" % result["setup_pointer"],
    )
    return 1 if not result["row_offset_match"] or result["index_mismatches"] else 0


if __name__ == "__main__":
    sys.exit(main())
