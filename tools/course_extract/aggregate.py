#!/usr/bin/env python3
"""Aggregate explicit local MAME CSV runs through the tracked verifier."""

from __future__ import annotations

import argparse
import collections
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import arcade_terrain as T
import verify_floor as V


def run_spec(value: str) -> tuple[int, list[str]]:
    level_text, separator, names_text = value.partition(":")
    if not separator:
        raise argparse.ArgumentTypeError("run spec must be LEVEL:RUN[,RUN...]")
    try:
        level = int(level_text)
    except ValueError as error:
        raise argparse.ArgumentTypeError("run spec level must be an integer") from error
    if level < 0 or level >= len(T.LEVEL_NAMES):
        raise argparse.ArgumentTypeError(
            f"run spec level must be 0..{len(T.LEVEL_NAMES) - 1}"
        )
    names = [name.strip() for name in names_text.split(",") if name.strip()]
    if not names:
        raise argparse.ArgumentTypeError("run spec must name at least one run directory")
    return level, names


def aggregate(
    img: T.Image,
    runs_dir: Path,
    level: int,
    runs: list[str],
    label: str,
) -> list[tuple]:
    totals = {
        "floor": 0,
        "floor_ok": 0,
        "floor_unresolved": 0,
        "sampler": 0,
        "sampler_ok": 0,
        "sampler_unresolved": 0,
        "landings": 0,
        "landings_ok": 0,
        "sloped": 0,
        "dynamic": 0,
    }
    unique_positions = set()
    cells = set()
    kinds = collections.Counter()
    bad = []
    for run in runs:
        log_path = runs_dir / run / "log.csv"
        if not log_path.is_file():
            raise ValueError(f"run {run!r} has no readable log at {log_path}")
        lvl = T.build_level(img, level)
        result = V.compare(log_path, img, lvl)
        totals["floor"] += result["floor_n"]
        totals["floor_ok"] += result["floor_ok"]
        totals["floor_unresolved"] += result["floor_unresolved"]
        totals["sampler"] += result["samp_n"]
        totals["sampler_ok"] += result["samp_ok"]
        totals["sampler_unresolved"] += result["samp_unresolved"]
        totals["landings"] += result["land_n"]
        totals["landings_ok"] += result["land_ok"]
        totals["sloped"] += result["sloped"]
        totals["dynamic"] += result["dyn_samples"]
        unique_positions |= result["uniq"]
        cells |= result["cells"]
        kinds.update(result["kinds"])
        bad += result["floor_bad"][:3] + result["samp_bad"][:3]
    print(
        f"{label} L{level}: runs {len(runs)} "
        f"floor {totals['floor_ok']}/{totals['floor']} "
        f"({totals['floor_unresolved']} unresolved, sloped-cell {totals['sloped']}, "
        f"dynamic-cell {totals['dynamic']}, unique xy {len(unique_positions)}, "
        f"cells {len(cells)}); sampler16 {totals['sampler_ok']}/{totals['sampler']} "
        f"({totals['sampler_unresolved']} unresolved); "
        f"landings {totals['landings_ok']}/{totals['landings']} "
        f"kinds {dict(kinds)} mismatches {len(bad)}"
    )
    return bad


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--image", required=True, help="assembled 68010 image")
    parser.add_argument("--runs-dir", required=True, help="directory containing RUN/log.csv")
    parser.add_argument(
        "--unmodified",
        action="append",
        default=[],
        type=run_spec,
        metavar="LEVEL:RUN[,RUN...]",
    )
    parser.add_argument(
        "--forced",
        action="append",
        default=[],
        type=run_spec,
        metavar="LEVEL:RUN[,RUN...]",
    )
    args = parser.parse_args(argv)
    if not args.unmodified and not args.forced:
        parser.error("provide at least one --unmodified or --forced run spec")
    runs_dir = Path(args.runs_dir)
    if not runs_dir.is_dir():
        parser.error(f"runs directory does not exist: {runs_dir}")
    try:
        img = T.Image(args.image)
        all_bad = []
        for level, runs in args.unmodified:
            all_bad += aggregate(img, runs_dir, level, runs, "UNMODIFIED")
        for level, runs in args.forced:
            all_bad += aggregate(img, runs_dir, level, runs, "FORCED-LEVEL")
    except (ValueError, IndexError) as error:
        parser.error(f"verification input/decode failed: {error}")
    for mismatch in all_bad[:10]:
        print(" ", mismatch)
    return 1 if all_bad else 0


if __name__ == "__main__":
    sys.exit(main())
