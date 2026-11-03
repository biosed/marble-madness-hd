#!/usr/bin/env python3
"""Promote reviewed Practice/Beginner dynamic-owner evidence to tracked data."""

from __future__ import annotations

import argparse
import hashlib
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parent))
import arcade_terrain as terrain  # noqa: E402

REPORT_SHA256 = "ed5e5fab09ee1eeb68cdafe38f5484601896fb0ec9557305ab4f115b6f2fb58c"
REPORT_SEMANTIC_SHA256 = (
    "d79b77acb7cb916a3c4727b140512fdaa989139c5056081cd8812b7faed51246"
)
FORMAT = "arcade-course-dynamic-sidecar-review-v3"
LEVELS = (("practice", 0), ("beginner", 1))
EVIDENCE_TO_NATIVE_CORNER = (0, 1, 3, 2)
EVIDENCE_TO_DECODE_LANE = (1, 0, 3, 2)


def canonical_bytes(value: object) -> bytes:
    return (
        json.dumps(value, ensure_ascii=True, separators=(",", ":"), sort_keys=True)
        + "\n"
    ).encode("ascii")


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def load_json(path: Path) -> dict:
    value = json.loads(path.read_bytes())
    if not isinstance(value, dict):
        raise ValueError(f"expected JSON object: {path}")
    return value


def program_steps(name: str) -> list[dict]:
    if name == "practice":
        return [
            {"op": "hold", "bodies": 150},
            {"op": "trigger_once", "rect": [16, 16, 3, 3], "players": "either"},
            {
                "op": "animate",
                "first": 0,
                "last": 5,
                "rate_bodies": 2,
                "repeat_start": False,
            },
            {"op": "hold", "bodies": 45},
            {
                "op": "animate",
                "first": 5,
                "last": 0,
                "rate_bodies": 10,
                "repeat_start": True,
            },
            {"op": "hold", "bodies": 5},
            {"op": "delete_freeze"},
        ]
    return [
        {
            "op": "animate",
            "first": 0,
            "last": 6,
            "rate_bodies": 2,
            "repeat_start": False,
        },
        {"op": "hold", "bodies": 15},
        {
            "op": "animate",
            "first": 6,
            "last": 0,
            "rate_bodies": 2,
            "repeat_start": True,
        },
        {"op": "hold", "bodies": 30},
        {
            "op": "animate",
            "first": 0,
            "last": 6,
            "rate_bodies": 2,
            "repeat_start": True,
        },
        {"op": "jump", "target_step": 1},
    ]


def build_bindings(report_level: dict, stage: dict) -> list[dict]:
    stage_cells = {(cell["a"], cell["b"]): cell for cell in stage["cells"]}
    bindings: list[dict] = []
    for affected in report_level["physical_ownership"]["affected_cells"]:
        a, b = affected["cell"]
        owners = affected["dynamic_word_by_corner"]
        stage_cell = stage_cells.get((a, b))
        if stage_cell is None:
            raise ValueError(f"dynamic cell {(a, b)} missing from tracked stage")
        if owners != stage_cell["dynamic_corner_word_indices"]:
            raise ValueError(f"dynamic owners changed at {(a, b)}")
        for evidence_corner, word_index in enumerate(owners):
            if word_index is None:
                continue
            bindings.append(
                {
                    "a": a,
                    "b": b,
                    "decode_lane": EVIDENCE_TO_DECODE_LANE[evidence_corner],
                    "evidence_corner": ("P00", "P10", "P11", "P01")[evidence_corner],
                    "evidence_corner_index": evidence_corner,
                    "native_corner_index": EVIDENCE_TO_NATIVE_CORNER[evidence_corner],
                    "word_index": word_index,
                }
            )
    return bindings


def resolved_state_deltas(report_level: dict, bindings: list[dict]) -> list[dict]:
    output = []
    for state in report_level["physical_ownership"]["states"]:
        cells = {tuple(cell["cell"]): cell for cell in state["cells"]}
        deltas = []
        for binding in bindings:
            raw = cells[(binding["a"], binding["b"])][
                "physical_corners_P00_P10_P11_P01"
            ][binding["evidence_corner_index"]]
            deltas.append((raw - 0x4000) * 8)
        output.append(
            {
                "binding_deltas_q": deltas,
                "state": state["state"],
                "words": state["words"],
            }
        )
    return output


def resolve_vector(
    image: terrain.Image, level_index: int, words: list[int], bindings: list[dict]
) -> list[int]:
    level = terrain.build_level(image, level_index)
    terrain.set_dynamic_words(image, level, words, "promoted_runtime_variant")
    result = []
    for binding in bindings:
        raw = level.quad(binding["a"], binding["b"])[binding["evidence_corner_index"]]
        if raw is None:
            raise ValueError(f"unresolved promoted binding {binding}")
        result.append((raw - 0x4000) * 8)
    return result


def validate_variant_consistency(
    bindings: list[dict], states: list[dict], startup_vectors: list[dict]
) -> int:
    variants: dict[tuple[int, int], int] = {}
    for vector in [*states, *startup_vectors]:
        deltas = vector["binding_deltas_q"]
        words = vector["words"]
        if len(deltas) != len(bindings):
            raise ValueError("dynamic vector does not cover every binding")
        for binding_index, (binding, delta_q) in enumerate(zip(bindings, deltas)):
            word_index = binding["word_index"]
            if word_index >= len(words):
                raise ValueError("dynamic vector does not cover its referenced word")
            key = (binding_index, words[word_index])
            previous = variants.setdefault(key, delta_q)
            if previous != delta_q:
                raise ValueError(
                    f"conflicting dynamic decode for binding/raw {key}: "
                    f"{previous} != {delta_q}"
                )
    return len(variants)


def build_payload(image_path: Path, evidence_path: Path, stage_dir: Path) -> dict:
    evidence_bytes = evidence_path.read_bytes()
    if sha256(evidence_bytes) != REPORT_SHA256:
        raise ValueError("dynamic-owner report SHA-256 is not the approved review")
    report = json.loads(evidence_bytes)
    if report.get("format") != "marble-practice-beginner-dynamic-owner-evidence-v3":
        raise ValueError("dynamic-owner report format is not the approved review")
    image = terrain.Image(image_path)
    if image.sha256 != report["source"]["assembled_program_sha256"]:
        raise ValueError("assembled image does not match dynamic-owner evidence")

    levels = []
    practice_p0 = report["practice"]["physical_ownership"]["states"][0]["words"]
    for name, level_index in LEVELS:
        stage_path = stage_dir / f"arcade_{name}.course-stage.json"
        stage_bytes = stage_path.read_bytes()
        stage = json.loads(stage_bytes)
        bindings = build_bindings(report[name], stage)
        states = resolved_state_deltas(report[name], bindings)
        startup_vectors = [
            {
                "binding_deltas_q": resolve_vector(
                    image, level_index, [0] * 112, bindings
                ),
                "name": "power_on_zero",
                "words": [0] * (9 if name == "practice" else 12),
            }
        ]
        if name == "beginner":
            startup_vectors.append(
                {
                    "binding_deltas_q": resolve_vector(
                        image,
                        level_index,
                        practice_p0 + [0] * (112 - len(practice_p0)),
                        bindings,
                    ),
                    "name": "stale_practice_p0",
                    "words": practice_p0 + [0] * (12 - len(practice_p0)),
                }
            )
        variant_count = validate_variant_consistency(bindings, states, startup_vectors)
        owner = report[name]["owner"]
        levels.append(
            {
                "activation": ("setup_streamed" if name == "practice" else "streamed"),
                "bindings": bindings,
                "course_id": level_index + 1,
                "level": level_index,
                "name": name,
                "owner": {
                    "source_mode": owner["mode"],
                    "source_tag": owner["tag"],
                    "stream_window_min_max_inclusive": owner["window"],
                    "x": owner["x"],
                    "y": owner["y"],
                    "z": owner["z"],
                },
                "program_steps": program_steps(name),
                "resolved_states": states,
                "stage_artifact": stage_path.name,
                "stage_artifact_sha256": sha256(stage_bytes),
                "startup_vectors": startup_vectors,
                "summary": {
                    "affected_cells": report[name]["physical_ownership"][
                        "affected_cell_count"
                    ],
                    "binding_count": len(bindings),
                    "state_count": len(states),
                    "variant_count": variant_count,
                },
            }
        )

    return {
        "format": FORMAT,
        "global_runtime": {
            "body_rate_hz": 30,
            "power_on_word_fill": 0,
            "race_setup_clears_words": False,
            "simulation_rate_hz": 120,
            "stream_position": report["stream_position"],
            "ticks_per_object_body": 4,
            "word_count": 112,
            "write_order": (
                "drain_previous_patch_then_stream_and_owner_update_queue_for_next_body"
            ),
        },
        "levels": levels,
        "production": {
            "arcade_stream_position_proved": True,
            "native_level_wired": False,
            "native_stream_position_wired": False,
            "renderer_live_vertices_wired": False,
            "status": "review_data_and_cpu_runtime_only",
        },
        "source": {
            "assembled_program_sha256": image.sha256,
            "dynamic_owner_report_sha256": REPORT_SHA256,
            "dynamic_owner_semantic_sha256": REPORT_SEMANTIC_SHA256,
        },
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--image", required=True, type=Path)
    parser.add_argument("--evidence", required=True, type=Path)
    parser.add_argument("--stage-dir", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        payload = canonical_bytes(
            build_payload(args.image, args.evidence, args.stage_dir)
        )
        if args.check:
            if args.out.read_bytes() != payload:
                raise ValueError(f"promoted output differs: {args.out}")
        else:
            args.out.parent.mkdir(parents=True, exist_ok=True)
            args.out.write_bytes(payload)
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(f"{args.out}: sha256={sha256(payload)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
