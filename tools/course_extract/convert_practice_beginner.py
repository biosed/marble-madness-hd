#!/usr/bin/env python3
"""Build ROM-free Practice/Beginner conversion-stage terrain artifacts.

The outputs deliberately stop before marble-course v1.1.  Practice and
Beginner both contain runtime-owned terrain corners, while the currently
available evidence does not establish their complete startup/reset/mutation
programs.  A native course cannot encode JSON null corners, and replacing
them with zero or ROM table words would fabricate static geometry.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import sys
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parent))
import arcade_terrain as T  # noqa: E402


FORMAT = "arcade-course-conversion-stage-v1"
LEVELS = (0, 1)
OUTPUT_NAMES = {
    0: "arcade_practice.course-stage.json",
    1: "arcade_beginner.course-stage.json",
}
LEGACY_AUDIT_PATH = ROOT / "data" / "courses" / "review" / "legacy_candidate_audit.json"
BLOCKING_GATES = (
    "runtime_dynamic_overlay",
    "marble_camera_collision_scale",
    "mixed_zero_gameplay_semantics",
    "render_topology_and_fascia",
    "materials_and_regions",
    "goal_and_route",
    "walls_bars_and_objects",
)
class ConversionBlocked(ValueError):
    """The evidence-only stage is not eligible for native compilation."""


def canonical_bytes(value: object) -> bytes:
    return (
        json.dumps(value, ensure_ascii=True, separators=(",", ":"), sort_keys=True)
        + "\n"
    ).encode("ascii")


def sha256_bytes(value: bytes) -> str:
    return hashlib.sha256(value).hexdigest()


def sha256_path(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def build_stage(image: T.Image, level: T.Level) -> dict:
    if level.index not in LEVELS:
        raise ValueError(f"only Practice/Beginner levels {LEVELS} are supported")

    cells = []
    binding_count = 0
    affected_cells = 0
    states: Counter[str] = Counter()
    for (a, b), corners, _source_code in T.quad_grid(level):
        owners = level.quad_dynamic_word_indices(a, b)
        if any(value is None for value in corners):
            missing = [
                index
                for index, (value, owner) in enumerate(zip(corners, owners))
                if value is None and owner is None
            ]
            if missing:
                raise ValueError(
                    f"cell ({a},{b}) has unresolved corners without runtime owners: "
                    f"{missing}"
                )
        state = T.physical_state(corners)
        states[state] += 1
        bindings_here = sum(owner is not None for owner in owners)
        binding_count += bindings_here
        affected_cells += bindings_here != 0
        cells.append(
            {
                "a": a,
                "b": b,
                "collision_triangle_mask": T.COLLISION_TRIANGLE_MASK,
                "dynamic_corner_word_indices": list(owners),
                "native_corner_deltas_q": [
                    None if value is None else (value - 0x4000) * 8
                    for value in corners
                ],
                "physical_corners": list(corners),
                "physical_state": state,
                "visible_top_candidate_mask": T.visible_top_candidate_mask(corners),
            }
        )

    terrain_manifest = T.level_manifest(level)
    unresolved = [index // 2 for index in sorted(level.unresolved_dynamic_indices)]
    referenced = T.referenced_dynamic_word_indices(level)
    if unresolved != referenced:
        raise ValueError(
            f"{level.name} conversion expected every referenced runtime word to "
            f"remain unresolved; referenced={referenced}, unresolved={unresolved}"
        )

    cells_by_coordinate = {(cell["a"], cell["b"]): cell for cell in cells}
    start_cells = {
        "player_1": [level.header.word14 >> 8, level.header.word14 & 0xFF],
        "player_2": [level.header.word16 >> 8, level.header.word16 & 0xFF],
    }
    start_support_status = {}
    for player, coordinate in start_cells.items():
        cell = cells_by_coordinate.get(tuple(coordinate))
        if cell is None:
            status = "outside_declared_domain"
        elif any(value is None for value in cell["physical_corners"]):
            status = "unresolved_dynamic"
        elif all(value != 0 for value in cell["physical_corners"]):
            status = "static_nonzero"
        else:
            status = "mixed_or_zero_unapproved"
        start_support_status[player] = status

    return {
        "cells": cells,
        "conversion_contract": {
            "collision_corner_order": "P00,P10,P11,P01",
            "collision_triangle_mask_status": "proved_possible_planes",
            "coordinate_units": "raw_arcade_cells_and_signed_height_words_plus_native_q24.8_deltas",
            "marble_camera_collision_scale": None,
            "native_course_schema_target": "marble-course-v1.1",
            "native_geometry_mapping": {
                "cell_anchor_q": "[a*64,b*64]",
                "cell_size_q": 64,
                "height_delta_q": "(raw_height-0x4000)*8",
                "raw_zero_delta_q": -131072,
                "status": "established_geometry_transform_with_chosen_affine_z_origin",
            },
            "raw_zero_height_sentinel": 0,
            "visible_top_mask_status": "conservative_candidate_only",
        },
        "dynamic_overlay": {
            "affected_cell_count": affected_cells,
            "corner_binding_count": binding_count,
            "initial_word_state": None,
            "mutation_program": None,
            "owner": "runtime_height_word_table_0x40076e",
            "referenced_word_indices": referenced,
            "reset_word_state": None,
            "status": "unresolved",
            "unresolved_word_indices": unresolved,
        },
        "format": FORMAT,
        "level": level.index,
        "name": level.name,
        "production": {
            "blocking_gates": list(BLOCKING_GATES),
            "compiler_output": None,
            "native_course_ready": False,
            "runtime_wired": False,
        },
        "source": {
            "decoder_format": "arcade-terrain-physical-domain-v2",
            "source_image_sha256": image.sha256,
            "terrain_hashes": terrain_manifest["hashes"],
        },
        "start_cells": start_cells,
        "start_support_status": start_support_status,
        "summary": {
            "cell_count": len(cells),
            "physical_states": dict(sorted(states.items())),
        },
    }


def require_production_ready(stage: dict) -> None:
    production = stage.get("production")
    if not isinstance(production, dict) or not production.get("native_course_ready"):
        gates = production.get("blocking_gates", []) if isinstance(production, dict) else []
        raise ConversionBlocked(
            "native course/compiler output refused; unresolved gates: "
            + ", ".join(gates)
        )


def load_reviewed_legacy_audits() -> dict[int, dict]:
    fixture = json.loads(LEGACY_AUDIT_PATH.read_bytes())
    if fixture.get("format") != "arcade-practice-beginner-legacy-rejection-audit-v1":
        raise ValueError(f"unexpected legacy audit fixture format: {LEGACY_AUDIT_PATH}")
    records = {record["level"]: record for record in fixture.get("levels", [])}
    if set(records) != set(LEVELS):
        raise ValueError(f"legacy audit fixture must contain levels {LEVELS}")
    return records


def validate_stage_ownership_audit(level: T.Level, stage: dict, audit: dict) -> None:
    dynamic_cells = [
        cell for cell in stage["cells"]
        if any(owner is not None for owner in cell["dynamic_corner_word_indices"])
    ]
    derived = {
        "dynamic_affected_cell_extent": [
            min(cell["a"] for cell in dynamic_cells),
            min(cell["b"] for cell in dynamic_cells),
            max(cell["a"] for cell in dynamic_cells),
            max(cell["b"] for cell in dynamic_cells),
        ],
        "dynamic_affected_cells": len(dynamic_cells),
        "dynamic_start_players": [
            player for player, status in stage["start_support_status"].items()
            if status == "unresolved_dynamic"
        ],
        "dynamic_vertex_references": sum(
            0x800 <= level.codes[row][column] < 0x1000
            for row in range(len(level.codes))
            for column in range(0x16 - (row & 1))
        ),
    }
    mismatches = {
        key: (audit.get(key), value)
        for key, value in derived.items()
        if audit.get(key) != value
    }
    if audit.get("name") != stage["name"]:
        mismatches["name"] = (audit.get("name"), stage["name"])
    if mismatches:
        raise ValueError(f"tracked adjacent-ownership audit changed: {mismatches}")


def audit_rejected_legacy_candidate(
    image: T.Image,
    level: T.Level,
    stage: dict,
    candidate_path: Path,
    expected: dict,
) -> dict:
    """Compare the old candidate after its own defaults, never as stage input."""
    candidate_bytes = candidate_path.read_bytes()
    candidate = json.loads(candidate_bytes)
    if candidate.get("level") != level.index or candidate.get("name") != level.name:
        raise ValueError(f"legacy candidate identity mismatch: {candidate_path}")
    defaults = candidate.get("dynamic_default")
    if not isinstance(defaults, list) or not all(isinstance(word, int) for word in defaults):
        raise ValueError(f"legacy candidate lacks integer dynamic_default: {candidate_path}")

    T.set_dynamic_words(image, level, defaults, "rejected_candidate_default_audit")
    tracked = {
        (a, b): tuple(corners)
        for (a, b), corners, _source_code in T.quad_grid(level)
    }
    owners = {
        (cell["a"], cell["b"]): tuple(cell["dynamic_corner_word_indices"])
        for cell in stage["cells"]
    }
    legacy = {
        (cell["a"], cell["b"]): tuple(cell["corners"])
        for cell in candidate.get("cells", [])
    }
    if len(legacy) != len(candidate.get("cells", [])):
        raise ValueError(f"legacy candidate has duplicate cell coordinates: {candidate_path}")

    shared = sorted(tracked.keys() & legacy.keys())
    exact_shared = sum(tracked[cell] == legacy[cell] for cell in shared)
    exterior = sorted(legacy.keys() - tracked.keys())
    exterior_mixed = sum(
        any(value == 0 for value in legacy[cell])
        and any(value != 0 for value in legacy[cell])
        for cell in exterior
    )
    omitted = sorted(tracked.keys() - legacy.keys())
    static_all_zero = sum(
        all(value == 0 for value in tracked[cell])
        and not any(owner is not None for owner in owners[cell])
        for cell in omitted
    )
    dynamic_default_zero = sum(
        all(value == 0 for value in tracked[cell])
        and any(owner is not None for owner in owners[cell])
        for cell in omitted
    )
    dynamic_vertex_references = sum(
        0x800 <= level.codes[row][column] < 0x1000
        for row in range(len(level.codes))
        for column in range(0x16 - (row & 1))
    )
    dynamic_cells = [
        cell for cell in stage["cells"]
        if any(owner is not None for owner in cell["dynamic_corner_word_indices"])
    ]
    dynamic_extent = [
        min(cell["a"] for cell in dynamic_cells),
        min(cell["b"] for cell in dynamic_cells),
        max(cell["a"] for cell in dynamic_cells),
        max(cell["b"] for cell in dynamic_cells),
    ]
    starts = stage["start_cells"]
    dynamic_start_players = [
        player
        for player, cell in starts.items()
        if tuple(cell) in owners and any(owner is not None for owner in owners[tuple(cell)])
    ]
    result = {
        "candidate_cells": len(legacy),
        "candidate_default_sha256": T.canonical_sha256(defaults),
        "candidate_sha256": sha256_bytes(candidate_bytes),
        "dynamic_affected_cell_extent": dynamic_extent,
        "dynamic_affected_cells": len(dynamic_cells),
        "dynamic_default_zero_omissions": dynamic_default_zero,
        "dynamic_start_players": dynamic_start_players,
        "dynamic_vertex_references": dynamic_vertex_references,
        "exact_shared_cells": exact_shared,
        "exterior_mixed_zero_cells": exterior_mixed,
        "exterior_total_cells": len(exterior),
        "rejection": "bakes_runtime_words_and_does_not_match_full_physical_domain",
        "shared_cells": len(shared),
        "static_all_zero_omissions": static_all_zero,
    }
    mismatches = {
        key: (expected_value, result.get(key))
        for key, expected_value in expected.items()
        if key not in ("level", "name") and result.get(key) != expected_value
    }
    if exterior_mixed != len(exterior):
        mismatches["exterior_total_is_mixed_zero"] = (True, False)
    if exact_shared != len(shared):
        mismatches["all_shared_cells_match"] = (True, False)
    if mismatches:
        raise ValueError(f"legacy candidate rejection audit changed: {mismatches}")
    return result


def build_outputs(
    image_path: Path,
    candidate_dir: Path | None = None,
) -> tuple[dict[str, bytes], dict]:
    image = T.Image(image_path)
    reviewed_audits = load_reviewed_legacy_audits()
    payloads: dict[str, bytes] = {}
    level_records = []
    for level_index in LEVELS:
        level = T.build_level(image, level_index)
        stage = build_stage(image, level)
        name = OUTPUT_NAMES[level_index]
        payload = canonical_bytes(stage)
        payloads[name] = payload
        legacy_audit = reviewed_audits[level_index]
        validate_stage_ownership_audit(level, stage, legacy_audit)
        if candidate_dir is not None:
            audit_rejected_legacy_candidate(
                image,
                level,
                stage,
                candidate_dir / f"{stage['name']}.json",
                legacy_audit,
            )
        level_records.append(
            {
                "affected_dynamic_cells": stage["dynamic_overlay"]["affected_cell_count"],
                "artifact": name,
                "artifact_sha256": sha256_bytes(payload),
                "cell_count": stage["summary"]["cell_count"],
                "dynamic_corner_bindings": stage["dynamic_overlay"]["corner_binding_count"],
                "level": level_index,
                "name": stage["name"],
                "physical_states": stage["summary"]["physical_states"],
                "rejected_legacy_candidate_audit": legacy_audit,
                "referenced_dynamic_words": stage["dynamic_overlay"][
                    "referenced_word_indices"
                ],
                "source_terrain_hashes": stage["source"]["terrain_hashes"],
                "start_support_status": stage["start_support_status"],
            }
        )

    manifest = {
        "format": "arcade-practice-beginner-conversion-manifest-v1",
        "generator_sha256": sha256_path(Path(__file__)),
        "legacy_candidate_audit_fixture_sha256": sha256_path(LEGACY_AUDIT_PATH),
        "levels": level_records,
        "limitations": [
            "The established terrain transform is cell anchor [a*64,b*64] q and height delta (raw-0x4000)*8 q; marble, camera, and collision scale acceptance remains open.",
            "Runtime-owned terrain corners remain null and carry exact direct word ownership; no ROM/default/zero substitution is permitted.",
            "Render masks are conservative nonzero-corner candidates, not final raster/fascia topology.",
            "No material, region, goal, route, wall, bar, object, play-band, mixed-zero behavior, or fascia is inferred.",
            "Native marble-course JSON, generated C/header output, and runtime wiring are intentionally absent until every blocking gate closes.",
        ],
        "native_course_compiler": {
            "output": None,
            "schema_target": "marble-course-v1.1",
            "status": "blocked",
        },
        "source_image_sha256": image.sha256,
    }
    return payloads, manifest


def write_or_check(path: Path, payload: bytes, check: bool) -> None:
    if check:
        try:
            existing = path.read_bytes()
        except OSError as error:
            raise ValueError(f"cannot check {path}: {error}") from error
        if existing != payload:
            raise ValueError(f"generated artifact differs: {path}")
        return
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(payload)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--image", required=True, type=Path)
    parser.add_argument(
        "--legacy-candidate-dir",
        type=Path,
        help="optionally re-check the tracked rejection audit against old candidates",
    )
    parser.add_argument(
        "--out-dir",
        type=Path,
        default=ROOT / "data" / "courses" / "review",
    )
    parser.add_argument(
        "--check",
        action="store_true",
        help="verify that tracked outputs are byte-identical instead of writing",
    )
    args = parser.parse_args()

    try:
        payloads, manifest = build_outputs(args.image, args.legacy_candidate_dir)
        for name, payload in payloads.items():
            write_or_check(args.out_dir / name, payload, args.check)
        write_or_check(
            args.out_dir / "conversion_manifest.json",
            canonical_bytes(manifest),
            args.check,
        )
    except (OSError, ValueError) as error:
        parser.error(str(error))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
