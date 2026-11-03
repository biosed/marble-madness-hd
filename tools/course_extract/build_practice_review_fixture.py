#!/usr/bin/env python3
"""Build a ROM-free, deliberately incomplete Practice terrain fixture.

The emitted wrapper contains a canonical ``marble-course`` candidate, but the
candidate intentionally has no route or goal.  It is suitable for exercising
the reviewed terrain and dynamic-corner identity chain; it is not a production
course and the production compiler must continue to reject it at the route
gate.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
DEFAULT_REVIEW_DIR = ROOT / "data" / "courses" / "review"

FORMAT = "marble-course-review-fixture-v1"
STAGE_NAME = "arcade_practice.course-stage.json"
STAGE_SHA256 = (
    "c945a0891eb9f9d8d5858f4cf89b5efdd411856d55fd6d8ddbf3fa608a9173eb"
)
NATIVE_MAP_NAME = "arcade_practice_beginner.native-map.json"
NATIVE_MAP_SHA256 = (
    "247d5e110d71a7adf74740315aa082c0404692bbd0d2111de7eda7495167481c"
)
DYNAMIC_NAME = "arcade_practice_beginner.dynamic.json"
DYNAMIC_SHA256 = (
    "9dbe5af4f8abadd022309229b89d7693ca42544e966fedb810e5a78b8a7a9029"
)

PATCH_ID = 0
COURSE_ID = 1
CELL_SIZE_Q = 64
ZERO_SENTINEL_Q = -131072
PATCH_CELL_CORNERS_I32 = 1 << 3
FEATURE_CELL_CORNERS_I32 = 1 << 4
FEATURE_RENDER_MASKS = 1 << 5
FEATURE_ZERO_SENTINEL = 1 << 6
FEATURE_FLAGS = (
    FEATURE_CELL_CORNERS_I32 | FEATURE_RENDER_MASKS | FEATURE_ZERO_SENTINEL
)
REVIEW_TO_NATIVE_CORNER = (0, 1, 3, 2)
REVIEW_CORNERS = ("P00", "P10", "P11", "P01")

EXPECTED_MAPPING_HASHES = {
    "cell_corner_targets_sha256": (
        "0bc759cfee56b5593c696a55c1da2e831d37f4029343fcf188a079b4f8ec2dec"
    ),
    "cell_map_sha256": (
        "602ea0bdcd07fb92cf4982bc7f5ebb01780f5c938b2ac07a547a30eb976aec12"
    ),
    "dynamic_bindings_sha256": (
        "9cdabe76aed1d0eb9c4190a0c2e630534d68afac8021d6aaf8490d0c4587c9cd"
    ),
}
EXPECTED_TERRAIN_HASHES = {
    "collision_masks_sha256": (
        "6df5a9ae9b65d886df856d5c6f19daf6c0ebd12113c6159dad1dbf7bf5c52541"
    ),
    "dynamic_corner_bindings_sha256": (
        "f3af1f58f0c03cd381d056138b7fbfd43c09e668c0ae67e1563b9962ecb732c4"
    ),
    "physical_corners_sha256": (
        "f9367e434ff75ae842cc8ba6cf158f0752f7c8753d8570287f7b9984354f7a88"
    ),
    "render_candidate_masks_sha256": (
        "fd80fad642a5a8240271d8e5c4938c722bc28cb91bbbf6e0d197d6646aab0ccd"
    ),
    "source_vertex_codes_sha256": (
        "23eafa859c6cf411fa84aa17f15dd83a17d572fc9dc0acb016c2a06fa265bf01"
    ),
}


def canonical_bytes(value: object) -> bytes:
    return (
        json.dumps(value, ensure_ascii=True, separators=(",", ":"), sort_keys=True)
        + "\n"
    ).encode("ascii")


def sha256(raw: bytes) -> str:
    return hashlib.sha256(raw).hexdigest()


def require_nonproduction_output(path: Path) -> None:
    production_root = (ROOT / "data" / "courses").resolve()
    resolved = path.resolve()
    if resolved == production_root or resolved.is_relative_to(production_root):
        raise ValueError(
            f"review fixture output must stay outside {production_root}: {path}"
        )


def _reject_duplicate_keys(pairs: list[tuple[str, object]]) -> dict:
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError(f"duplicate JSON key {key!r}")
        result[key] = value
    return result


def load_approved_json(path: Path, expected_sha256: str) -> dict:
    raw = path.read_bytes()
    actual = sha256(raw)
    if actual != expected_sha256:
        raise ValueError(
            f"approved artifact changed: {path}: {actual} != {expected_sha256}"
        )
    value = json.loads(raw, object_pairs_hook=_reject_duplicate_keys)
    if not isinstance(value, dict):
        raise ValueError(f"expected JSON object: {path}")
    return value


def _named_level(payload: dict, name: str, description: str) -> dict:
    levels = payload.get("levels")
    if not isinstance(levels, list):
        raise ValueError(f"{description} has no level list")
    matches = [value for value in levels if value.get("name") == name]
    if len(matches) != 1:
        raise ValueError(f"{description} needs exactly one {name} record")
    return matches[0]


def _validate_sources(stage: dict, native_map: dict, dynamic: dict) -> tuple[dict, dict]:
    if stage.get("format") != "arcade-course-conversion-stage-v1":
        raise ValueError("unexpected Practice conversion-stage format")
    if stage.get("name") != "practice" or stage.get("level") != 0:
        raise ValueError("conversion stage is not Practice level 0")
    if stage.get("source", {}).get("terrain_hashes") != EXPECTED_TERRAIN_HASHES:
        raise ValueError("Practice terrain component hashes changed")
    if stage.get("production") != {
        "blocking_gates": [
            "runtime_dynamic_overlay",
            "marble_camera_collision_scale",
            "mixed_zero_gameplay_semantics",
            "render_topology_and_fascia",
            "materials_and_regions",
            "goal_and_route",
            "walls_bars_and_objects",
        ],
        "compiler_output": None,
        "native_course_ready": False,
        "runtime_wired": False,
    }:
        raise ValueError("Practice conversion stage no longer has its blocked gate")
    contract = stage.get("conversion_contract", {})
    if contract.get("marble_camera_collision_scale") is not None:
        raise ValueError("Practice scale unexpectedly became accepted")
    if contract.get("native_geometry_mapping") != {
        "cell_anchor_q": "[a*64,b*64]",
        "cell_size_q": CELL_SIZE_Q,
        "height_delta_q": "(raw_height-0x4000)*8",
        "raw_zero_delta_q": ZERO_SENTINEL_Q,
        "status": "established_geometry_transform_with_chosen_affine_z_origin",
    }:
        raise ValueError("Practice native geometry transform changed")

    if native_map.get("format") != "arcade-course-native-cell-map-review-v1":
        raise ValueError("unexpected native-map format")
    if native_map.get("production") != {
        "asset_content_hash": None,
        "native_course_ready": False,
        "native_level_wired": False,
        "renderer_live_vertices_wired": False,
        "runtime_sidecar_ready": False,
        "status": "review_cell_identity_map_only",
    }:
        raise ValueError("native map no longer has its review-only gate")
    if native_map.get("source", {}).get("dynamic_review_sha256") != DYNAMIC_SHA256:
        raise ValueError("native map targets another dynamic review artifact")

    if dynamic.get("format") != "arcade-course-dynamic-sidecar-review-v3":
        raise ValueError("unexpected dynamic-review format")
    if dynamic.get("production") != {
        "arcade_stream_position_proved": True,
        "native_level_wired": False,
        "native_stream_position_wired": False,
        "renderer_live_vertices_wired": False,
        "status": "review_data_and_cpu_runtime_only",
    }:
        raise ValueError("dynamic review no longer has its unwired production gate")

    map_level = _named_level(native_map, "practice", "native map")
    dynamic_level = _named_level(dynamic, "practice", "dynamic review")
    if map_level.get("stage_artifact") != STAGE_NAME or map_level.get(
        "stage_artifact_sha256"
    ) != STAGE_SHA256:
        raise ValueError("native map targets another Practice stage")
    if dynamic_level.get("stage_artifact") != STAGE_NAME or dynamic_level.get(
        "stage_artifact_sha256"
    ) != STAGE_SHA256:
        raise ValueError("dynamic review targets another Practice stage")
    if map_level.get("mapping_hashes") != EXPECTED_MAPPING_HASHES:
        raise ValueError("Practice native mapping component hashes changed")
    return map_level, dynamic_level


def _course_candidate(
    stage: dict, map_level: dict
) -> tuple[dict, dict[tuple[int, int], dict]]:
    layout = map_level.get("native_patch_contract")
    if layout != {
        "cell_index_formula": "b*columns+a",
        "cell_index_order": "row_major_b_then_a",
        "cell_size_q": CELL_SIZE_Q,
        "columns": 101,
        "origin_cell": [0, 0],
        "origin_xy_q": [0, 0],
        "patch_cell_capacity": 10201,
        "patch_id": PATCH_ID,
        "rows": 101,
    }:
        raise ValueError("Practice native patch contract changed")
    columns = layout["columns"]
    rows = layout["rows"]
    stage_cells = stage.get("cells")
    if not isinstance(stage_cells, list) or len(stage_cells) != 3440:
        raise ValueError("Practice stage no longer has 3,440 reviewed cells")
    stage_by_coordinate: dict[tuple[int, int], dict] = {}
    for cell in stage_cells:
        coordinate = (cell.get("a"), cell.get("b"))
        if not all(isinstance(value, int) for value in coordinate):
            raise ValueError("Practice stage contains a non-integer coordinate")
        if coordinate in stage_by_coordinate:
            raise ValueError(f"duplicate Practice cell coordinate {coordinate}")
        stage_by_coordinate[coordinate] = cell

    mapped_coordinates = {
        (item.get("review_a"), item.get("review_b"))
        for item in map_level.get("cell_map", [])
    }
    if mapped_coordinates != set(stage_by_coordinate):
        raise ValueError("Practice native map does not cover stage cells exactly")
    for item in map_level["cell_map"]:
        a = item["review_a"]
        b = item["review_b"]
        if item != {
            "cell_index": b * columns + a,
            "patch_id": PATCH_ID,
            "review_a": a,
            "review_b": b,
        }:
            raise ValueError(f"changed native cell mapping at {(a, b)}")

    cell_rows = []
    corner_rows = []
    render_rows = []
    for b in range(rows):
        cells_row = []
        corners_row = []
        renders_row = []
        for a in range(columns):
            cell = stage_by_coordinate.get((a, b))
            if cell is None:
                cells_row.append([0, 0, 0, 0])
                corners_row.append([ZERO_SENTINEL_Q] * 4)
                renders_row.append(0)
                continue
            if cell.get("collision_triangle_mask") != 3:
                raise ValueError(f"Practice collision mask changed at {(a, b)}")
            review_deltas = cell.get("native_corner_deltas_q")
            if not isinstance(review_deltas, list) or len(review_deltas) != 4:
                raise ValueError(f"malformed Practice corners at {(a, b)}")
            native_deltas = [ZERO_SENTINEL_Q] * 4
            for review_index, native_index in enumerate(REVIEW_TO_NATIVE_CORNER):
                delta = review_deltas[review_index]
                if delta is not None and not isinstance(delta, int):
                    raise ValueError(f"non-integer Practice corner at {(a, b)}")
                native_deltas[native_index] = (
                    ZERO_SENTINEL_Q if delta is None else delta
                )
            cells_row.append([0, 1, 3, 0])
            corners_row.append(native_deltas)
            # Authored physical triangles stay enabled.  The v1.1 sentinel
            # filter derives the conservative visible mask per resolved view.
            renders_row.append(3)
        cell_rows.append(cells_row)
        corner_rows.append(corners_row)
        render_rows.append(renders_row)

    maximum_delta = max(
        delta
        for cell in stage_cells
        for delta in cell["native_corner_deltas_q"]
        if delta is not None
    )
    course = {
        "anchors": [],
        "bounds_q": [
            0,
            0,
            ZERO_SENTINEL_Q,
            columns * CELL_SIZE_Q,
            rows * CELL_SIZE_Q,
            maximum_delta + CELL_SIZE_Q,
        ],
        "course_id": COURSE_ID,
        "feature_flags": FEATURE_FLAGS,
        "format": "marble-course",
        "name": "PRACTICE REVIEW TERRAIN - INCOMPLETE",
        "patches": [
            {
                "cell_height_rows_q32": corner_rows,
                "cell_rows": cell_rows,
                "cell_size_q": CELL_SIZE_Q,
                "columns": columns,
                "deck_thickness_q": 0,
                "flags": PATCH_CELL_CORNERS_I32,
                "height_rows_q": [[0] * (columns + 1) for _ in range(rows + 1)],
                "id": PATCH_ID,
                "layer": 0,
                "origin_q": [0, 0, 0],
                "render_triangle_rows": render_rows,
                "rows": rows,
                "style_id": 1,
                "zero_sentinel_delta_q": ZERO_SENTINEL_Q,
            }
        ],
        "q_shift": 8,
        "route": [],
        "schema_major": 1,
        "schema_minor": 1,
        "symbol": "practice_review_terrain",
        "types": [
            {
                "flags": 0,
                "id": 0,
                "material_id": 0,
                "name": "void",
                "render_style_id": 0,
                "wall_height_q": 0,
            },
            {
                "flags": 3,
                "id": 1,
                "material_id": 0,
                "name": "review_neutral_stone",
                "render_style_id": 1,
                "wall_height_q": 0,
            },
        ],
        "walls": [],
    }
    return course, stage_by_coordinate


def _validate_dynamic_bindings(
    course: dict,
    stage_by_coordinate: dict[tuple[int, int], dict],
    map_level: dict,
    dynamic_level: dict,
) -> list[dict]:
    mapped = map_level.get("dynamic_bindings")
    reviewed = dynamic_level.get("bindings")
    if not isinstance(mapped, list) or len(mapped) != 48:
        raise ValueError("Practice native map no longer has 48 dynamic bindings")
    if not isinstance(reviewed, list) or len(reviewed) != 48:
        raise ValueError("Practice dynamic review no longer has 48 bindings")
    if dynamic_level.get("summary") != {
        "affected_cells": 20,
        "binding_count": 48,
        "state_count": 6,
        "variant_count": 224,
    }:
        raise ValueError("Practice dynamic summary changed")
    columns = course["patches"][0]["columns"]
    corner_rows = course["patches"][0]["cell_height_rows_q32"]
    native_targets = set()
    for binding_id, (native, review) in enumerate(zip(mapped, reviewed)):
        a = review.get("a")
        b = review.get("b")
        review_corner = review.get("evidence_corner_index")
        if not isinstance(review_corner, int) or not 0 <= review_corner < 4:
            raise ValueError(f"invalid reviewed corner at binding {binding_id}")
        expected = {
            "binding_id": binding_id,
            "cell_index": b * columns + a,
            "corner_index": REVIEW_TO_NATIVE_CORNER[review_corner],
            "decode_lane": review.get("decode_lane"),
            "patch_id": PATCH_ID,
            "review_a": a,
            "review_b": b,
            "review_corner": REVIEW_CORNERS[review_corner],
            "review_corner_index": review_corner,
            "word_index": review.get("word_index"),
        }
        if native != expected:
            raise ValueError(f"native/review dynamic binding changed at {binding_id}")
        owners = stage_by_coordinate[(a, b)]["dynamic_corner_word_indices"]
        if owners[review_corner] != review["word_index"]:
            raise ValueError(f"stage owner changed at dynamic binding {binding_id}")
        target = (native["patch_id"], native["cell_index"], native["corner_index"])
        if target in native_targets:
            raise ValueError(f"duplicate native dynamic target {target}")
        native_targets.add(target)
        if corner_rows[b][a][native["corner_index"]] != ZERO_SENTINEL_Q:
            raise ValueError(f"dynamic base corner is not sentinel at {target}")
    if len(native_targets) != 48:
        raise ValueError("Practice dynamic bindings are not one-to-one")
    return mapped


def build_payload(review_dir: Path = DEFAULT_REVIEW_DIR) -> dict:
    stage = load_approved_json(review_dir / STAGE_NAME, STAGE_SHA256)
    native_map = load_approved_json(review_dir / NATIVE_MAP_NAME, NATIVE_MAP_SHA256)
    dynamic = load_approved_json(review_dir / DYNAMIC_NAME, DYNAMIC_SHA256)
    map_level, dynamic_level = _validate_sources(stage, native_map, dynamic)
    course, stage_by_coordinate = _course_candidate(stage, map_level)
    dynamic_bindings = _validate_dynamic_bindings(
        course, stage_by_coordinate, map_level, dynamic_level
    )
    summary = stage["summary"]
    if summary != {
        "cell_count": 3440,
        "physical_states": {
            "all_zero": 1667,
            "mixed_zero": 73,
            "nonzero": 1680,
            "unresolved_dynamic": 20,
        },
    }:
        raise ValueError("Practice physical-state summary changed")
    return {
        "course": course,
        "dynamic_bindings": dynamic_bindings,
        "format": FORMAT,
        "production": {
            "native_course_ready": False,
            "native_level_wired": False,
            "production_compiler_expected": "reject_missing_route_and_goal",
            "renderer_live_vertices_wired": False,
            "runtime_sidecar_ready": False,
            "status": "review_terrain_fixture_only",
        },
        "source": {
            "dynamic_review_artifact": DYNAMIC_NAME,
            "dynamic_review_sha256": DYNAMIC_SHA256,
            "mapping_hashes": EXPECTED_MAPPING_HASHES,
            "native_map_artifact": NATIVE_MAP_NAME,
            "native_map_sha256": NATIVE_MAP_SHA256,
            "stage_artifact": STAGE_NAME,
            "stage_artifact_sha256": STAGE_SHA256,
            "terrain_hashes": EXPECTED_TERRAIN_HASHES,
        },
        "summary": {
            "dynamic_binding_count": 48,
            "mapped_review_cell_count": 3440,
            "physical_states": summary["physical_states"],
            "reserved_void_cell_count": 6761,
        },
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--review-dir", type=Path, default=DEFAULT_REVIEW_DIR)
    parser.add_argument(
        "--out",
        type=Path,
        required=True,
        help="explicit build/temp output path; no production default exists",
    )
    parser.add_argument(
        "--check", action="store_true", help="fail unless --out is canonical and current"
    )
    args = parser.parse_args()
    try:
        require_nonproduction_output(args.out)
        payload = canonical_bytes(build_payload(args.review_dir))
        if args.check:
            if args.out.read_bytes() != payload:
                raise ValueError(f"review fixture output differs: {args.out}")
        else:
            args.out.parent.mkdir(parents=True, exist_ok=True)
            args.out.write_bytes(payload)
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(f"{args.out}: sha256={sha256(payload)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
