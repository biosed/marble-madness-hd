#!/usr/bin/env python3
"""Compare a local MAME CSV capture against decoded physical terrain."""

from __future__ import annotations

import argparse
import collections
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import arcade_terrain as T


def load(path: str | Path) -> list[dict]:
    source = Path(path)
    try:
        lines = source.read_text().splitlines()
    except OSError as error:
        raise ValueError(f"cannot read MAME CSV log {source}: {error}") from error
    rows = []
    for line_number, line in enumerate(lines, 1):
        parts = line.split(",")
        if len(parts) < 33:
            continue
        try:
            rows.append(
                {
                    "f": int(parts[0]),
                    "x": int(parts[1], 16),
                    "y": int(parts[2], 16),
                    "z": int(parts[3], 16),
                    "vx": T.s32(int(parts[4], 16)),
                    "vy": T.s32(int(parts[5], 16)),
                    "vz": T.s32(int(parts[6], 16)),
                    "st": int(parts[7], 16),
                    "air": int(parts[8], 16),
                    "tag": int(parts[9], 16),
                    "a": T.sext16(int(parts[10], 16)),
                    "b": T.sext16(int(parts[11], 16)),
                    "fa": int(parts[12]),
                    "fb": int(parts[13]),
                    "tri": int(parts[14]),
                    "lv": int(parts[15]),
                    "s": [T.sext16(int(value)) for value in parts[16:32]],
                    "dyn": parts[32],
                }
            )
        except ValueError as error:
            raise ValueError(
                f"invalid numeric field in {source} line {line_number}: {error}"
            ) from error
    if not rows:
        raise ValueError(f"MAME CSV log {source} has no rows with the 33 required fields")
    return rows


def set_dynamic(img: T.Image, lvl: T.Level, encoded: str) -> bool:
    if len(encoded) % 4:
        raise ValueError(
            f"runtime dynamic capture has {len(encoded)} hex digits; expected whole words"
        )
    try:
        words = [int(encoded[offset : offset + 4], 16) for offset in range(0, len(encoded), 4)]
    except ValueError as error:
        raise ValueError("runtime dynamic capture contains non-hex data") from error
    decoded = {2 * index: word for index, word in enumerate(words)}
    if lvl.dynamic == decoded:
        return False
    T.set_dynamic_words(img, lvl, words, f"runtime_log_capture_{len(words)}_words")
    return True


def slot_vertices(a: int, b: int) -> list[tuple[int, int]]:
    return [(a, b + 1), (a + 1, b + 1), (a + 1, b), (a, b)]


def kind(code: int) -> str:
    if code == 0:
        return "void"
    if code < 0x800:
        return "corner_table"
    if code < 0x1000:
        return "dynamic"
    if code < 0xF000:
        return "two_level"
    return "flat"


def vert_rc(lvl: T.Level, a: int, b: int) -> list[tuple[int, int]]:
    out = []
    for vertex in ((a, b), (a + 1, b), (a + 1, b + 1), (a, b + 1)):
        row, column = T.Level.vertex_to_rc(*vertex)
        if 0 <= row < len(lvl.codes) and 0 <= column < 0x16 - (row & 1):
            out.append((row, column))
    return out


def vertex_kinds(lvl: T.Level, a: int, b: int) -> set[str]:
    return {kind(lvl.codes[row][column]) for row, column in vert_rc(lvl, a, b)}


def compare(path: str | Path, img: T.Image, lvl: T.Level) -> dict:
    rows = load(path)
    result = {
        "floor_n": 0,
        "floor_ok": 0,
        "floor_unresolved": 0,
        "floor_bad": [],
        "samp_n": 0,
        "samp_ok": 0,
        "samp_unresolved": 0,
        "samp_bad": [],
        "land_n": 0,
        "land_ok": 0,
        "land_bad": [],
        "uniq": set(),
        "cells": set(),
        "kinds": collections.Counter(),
        "sloped": 0,
        "sloped_uniq": set(),
        "mixed": 0,
        "mixed_ok": 0,
        "tri": collections.Counter(),
        "st": collections.Counter(),
        "air": collections.Counter(),
        "dyn_states": set(),
        "dyn_samples": 0,
    }
    previous = None
    for row in rows:
        if row["lv"] != lvl.index:
            previous = None
            continue
        set_dynamic(img, lvl, row["dyn"])
        result["dyn_states"].add(row["dyn"])
        result["st"][row["st"]] += 1
        result["air"][row["air"]] += 1
        x, y, z = row["x"], row["y"], T.s32(row["z"])
        if row["a"] >= 0 and row["b"] >= 0 and row["st"] != 6:
            wanted = []
            for vertex in slot_vertices(row["a"], row["b"]):
                wanted.extend(lvl.vertex_out(*vertex))
            if any(value is None for value in wanted):
                result["samp_unresolved"] += 1
            else:
                result["samp_n"] += 1
                if wanted == row["s"]:
                    result["samp_ok"] += 1
                else:
                    result["samp_bad"].append(
                        (row["f"], row["a"], row["b"], wanted, row["s"])
                    )
        grounded = row["air"] == 0 and row["st"] in (0, 1, 5)
        if grounded:
            a, b = T.sext16(x >> 16) >> 3, T.sext16(y >> 16) >> 3
            q = lvl.quad(a, b)
            result["uniq"].add((x, y))
            result["cells"].add((a, b))
            result["kinds"].update(vertex_kinds(lvl, a, b))
            if any(value is None for value in q):
                result["floor_unresolved"] += 1
                previous = row
                continue
            floor = lvl.floor(x, y)
            result["floor_n"] += 1
            if len(set(q)) > 1:
                result["sloped"] += 1
                result["sloped_uniq"].add((x, y))
            if any(value == 0 for value in q):
                result["mixed"] += 1
                if floor == z:
                    result["mixed_ok"] += 1
            result["tri"][
                1 if (T.sext16(y >> 16) & 7) >= (T.sext16(x >> 16) & 7) else 0
            ] += 1
            if any(
                0x800 <= lvl.codes[grid_row][column] < 0x1000
                for grid_row, column in vert_rc(lvl, a, b)
            ):
                result["dyn_samples"] += 1
            if floor == z:
                result["floor_ok"] += 1
            else:
                result["floor_bad"].append(
                    (
                        row["f"],
                        x,
                        y,
                        z & 0xFFFFFFFF,
                        floor & 0xFFFFFFFF,
                        floor - z,
                        a,
                        b,
                        row["air"],
                        row["st"],
                        row["tag"],
                        q,
                    )
                )
            if previous is not None and previous["air"] == 2:
                result["land_n"] += 1
                if floor == z:
                    result["land_ok"] += 1
                else:
                    result["land_bad"].append(
                        (row["f"], x, y, z & 0xFFFFFFFF, floor & 0xFFFFFFFF)
                    )
        previous = row
    return result


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--image", required=True, help="assembled 68010 image")
    parser.add_argument("--log", required=True, help="33-field MAME CSV capture")
    parser.add_argument("--level", required=True, type=int, choices=range(len(T.LEVEL_NAMES)))
    args = parser.parse_args(argv)
    try:
        img = T.Image(args.image)
        lvl = T.build_level(img, args.level)
        result = compare(args.log, img, lvl)
    except (ValueError, IndexError) as error:
        parser.error(f"verification input/decode failed: {error}")
    print(
        f"{Path(args.log).name} L{args.level}: "
        f"floor {result['floor_ok']}/{result['floor_n']} exact "
        f"({result['floor_unresolved']} unresolved); "
        f"sampler16 {result['samp_ok']}/{result['samp_n']} "
        f"({result['samp_unresolved']} unresolved); "
        f"landings {result['land_ok']}/{result['land_n']}; "
        f"dynamic states {len(result['dyn_states'])}"
    )
    for bad in result["floor_bad"][:12]:
        print(
            "  FLOOR f=%d x=%08X y=%08X z=%08X floor=%08X "
            "delta=%.4f cell=%d,%d air=%d st=%d tag=%02X q=%s"
            % (
                bad[0], bad[1], bad[2], bad[3], bad[4], bad[5] / 65536,
                bad[6], bad[7], bad[8], bad[9], bad[10], bad[11],
            )
        )
    for bad in result["samp_bad"][:6]:
        print("  SAMP f=%d cell=%d,%d\n    want %s\n    ram  %s" % bad)
    for bad in result["land_bad"][:6]:
        print("  LAND f=%d x=%08X y=%08X z=%08X floor=%08X" % bad)
    return 1 if result["floor_bad"] or result["samp_bad"] or result["land_bad"] else 0


if __name__ == "__main__":
    sys.exit(main())
