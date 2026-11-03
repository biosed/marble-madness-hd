#!/usr/bin/env python3
"""Freeze reviewed Practice/Beginner cells into native patch/cell identities.

This is deliberately not a course-asset compiler.  It maps the already
approved review coordinates onto the rectangular, row-major identity required
by NativeCoursePatch and maps every reviewed dynamic corner binding onto the
NativeCourseDynamicCornerBinding target tuple.  Materials, regions, routes,
goals, walls, runtime wiring, and an immutable asset content hash remain absent.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
DEFAULT_REVIEW_DIR = ROOT / "data" / "courses" / "review"
DEFAULT_OUTPUT = DEFAULT_REVIEW_DIR / "arcade_practice_beginner.native-map.json"

FORMAT = "arcade-course-native-cell-map-review-v1"
CONVERSION_MANIFEST_SHA256 = (
    "cbb471aeda299e84ebd6271969eefc14211472992c5ed8674dd57fc7ef2244aa"
)
DYNAMIC_REVIEW_SHA256 = (
    "8bea408a0d6d549b600de98a68545f77948bdd90a2a905a8438e3b7c66ca9f61"
)
DYNAMIC_REVIEW_NAME = "arcade_practice_beginner.dynamic.json"
PRIMARY_TERRAIN_PATCH_ID = 0
CELL_SIZE_Q = 64
MAX_PATCH_DIMENSION = 512
MAX_CELLS = 262144
REVIEW_CORNERS = ("P00", "P10", "P11", "P01")
REVIEW_TO_NATIVE_CORNER = (0, 1, 3, 2)
REVIEW_TO_DECODE_LANE = (1, 0, 3, 2)


def canonical_bytes(value: object) -> bytes:
    return (
        json.dumps(value, ensure_ascii=True, separators=(",", ":"), sort_keys=True)
        + "\n"
    ).encode("ascii")


def sha256(value: bytes) -> str:
    return hashlib.sha256(value).hexdigest()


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


def _exact_level_records(values: object, description: str) -> dict[str, dict]:
    if not isinstance(values, list) or len(values) != 2:
        raise ValueError(f"{description} must contain exactly Practice and Beginner")
    records = {}
    for value in values:
        if not isinstance(value, dict) or not isinstance(value.get("name"), str):
            raise ValueError(f"malformed {description} record")
        name = value["name"]
        if name in records:
            raise ValueError(f"duplicate {description} level {name}")
        records[name] = value
    if set(records) != {"practice", "beginner"}:
        raise ValueError(f"unexpected {description} levels: {sorted(records)}")
    return records


def _validate_review_gates(
    manifest: dict, dynamic_review: dict
) -> tuple[dict[str, dict], dict[str, dict]]:
    if manifest.get("format") != "arcade-practice-beginner-conversion-manifest-v1":
        raise ValueError("unexpected conversion manifest format")
    compiler = manifest.get("native_course_compiler")
    if compiler != {
        "output": None,
        "schema_target": "marble-course-v1.1",
        "status": "blocked",
    }:
        raise ValueError("conversion manifest no longer has the approved blocked gate")
    if dynamic_review.get("format") != "arcade-course-dynamic-sidecar-review-v2":
        raise ValueError("unexpected dynamic review format")
    production = dynamic_review.get("production")
    if production != {
        "arcade_stream_position_proved": True,
        "native_level_wired": False,
        "native_stream_position_wired": False,
        "renderer_live_vertices_wired": False,
        "status": "review_data_and_cpu_runtime_only",
    }:
        raise ValueError("dynamic review production gate changed")
    return (
        _exact_level_records(manifest.get("levels"), "conversion manifest"),
        _exact_level_records(dynamic_review.get("levels"), "dynamic review"),
    )


def _native_layout(cells: list[dict]) -> dict:
    coordinates = [(cell.get("a"), cell.get("b")) for cell in cells]
    if not coordinates or not all(
        isinstance(a, int) and not isinstance(a, bool) and
        isinstance(b, int) and not isinstance(b, bool)
        for a, b in coordinates
    ):
        raise ValueError("stage cells need integer a/b coordinates")
    if len(set(coordinates)) != len(coordinates):
        raise ValueError("stage contains duplicate cell coordinates")
    min_a = min(a for a, _ in coordinates)
    min_b = min(b for _, b in coordinates)
    max_a = max(a for a, _ in coordinates)
    max_b = max(b for _, b in coordinates)
    if min_a != 0 or min_b != 0:
        raise ValueError("review-to-native mapping requires the approved zero origin")
    columns = max_a + 1
    rows = max_b + 1
    capacity = columns * rows
    if (
        columns > MAX_PATCH_DIMENSION
        or rows > MAX_PATCH_DIMENSION
        or capacity > MAX_CELLS
    ):
        raise ValueError("review grid exceeds native course-v1 patch limits")
    return {
        "cell_index_formula": "b*columns+a",
        "cell_index_order": "row_major_b_then_a",
        "cell_size_q": CELL_SIZE_Q,
        "columns": columns,
        "origin_cell": [0, 0],
        "origin_xy_q": [0, 0],
        "patch_cell_capacity": capacity,
        "patch_id": PRIMARY_TERRAIN_PATCH_ID,
        "rows": rows,
    }


def _map_level(stage: dict, dynamic: dict, manifest_record: dict) -> dict:
    name = stage.get("name")
    level_index = stage.get("level")
    if name != dynamic.get("name") or name != manifest_record.get("name"):
        raise ValueError("stage/dynamic/manifest level names disagree")
    if level_index != dynamic.get("level") or level_index != manifest_record.get("level"):
        raise ValueError(f"{name}: stage/dynamic/manifest level indices disagree")
    if dynamic.get("course_id") != level_index + 1:
        raise ValueError(f"{name}: course ID does not match the approved level index")
    production = stage.get("production")
    if not isinstance(production, dict) or production.get("native_course_ready") is not False:
        raise ValueError(f"{name}: stage unexpectedly claims native-course readiness")
    if production.get("runtime_wired") is not False or production.get("compiler_output") is not None:
        raise ValueError(f"{name}: stage unexpectedly claims production wiring")
    geometry = stage.get("conversion_contract", {}).get("native_geometry_mapping")
    if not isinstance(geometry, dict) or geometry.get("cell_size_q") != CELL_SIZE_Q:
        raise ValueError(f"{name}: approved native cell-size contract changed")
    if geometry.get("cell_anchor_q") != "[a*64,b*64]":
        raise ValueError(f"{name}: approved native XY mapping changed")

    cells = stage.get("cells")
    if not isinstance(cells, list) or len(cells) != manifest_record.get("cell_count"):
        raise ValueError(f"{name}: stage cell count disagrees with manifest")
    layout = _native_layout(cells)
    cell_map = []
    stage_by_coordinate = {}
    for cell in cells:
        a = cell["a"]
        b = cell["b"]
        cell_index = b * layout["columns"] + a
        mapping = {
            "cell_index": cell_index,
            "patch_id": PRIMARY_TERRAIN_PATCH_ID,
            "review_a": a,
            "review_b": b,
        }
        cell_map.append(mapping)
        stage_by_coordinate[(a, b)] = cell
    cell_map.sort(key=lambda item: (item["cell_index"], item["review_a"]))
    if len({item["cell_index"] for item in cell_map}) != len(cell_map):
        raise ValueError(f"{name}: native cell mapping is not one-to-one")
    corner_targets = [
        [
            item["review_a"],
            item["review_b"],
            review_corner_index,
            item["patch_id"],
            item["cell_index"],
            REVIEW_TO_NATIVE_CORNER[review_corner_index],
        ]
        for item in cell_map
        for review_corner_index in range(4)
    ]
    if len({tuple(target[3:]) for target in corner_targets}) != len(corner_targets):
        raise ValueError(f"{name}: native cell/corner mapping is not one-to-one")

    expected_dynamic = {}
    for (a, b), cell in stage_by_coordinate.items():
        owners = cell.get("dynamic_corner_word_indices")
        if not isinstance(owners, list) or len(owners) != 4:
            raise ValueError(f"{name}: malformed dynamic owners at {(a, b)}")
        for review_corner_index, word_index in enumerate(owners):
            if word_index is not None:
                expected_dynamic[(a, b, review_corner_index)] = word_index

    bindings = dynamic.get("bindings")
    expected_count = manifest_record.get("dynamic_corner_bindings")
    if not isinstance(bindings, list) or len(bindings) != expected_count:
        raise ValueError(f"{name}: dynamic binding count disagrees with manifest")
    if len(expected_dynamic) != expected_count:
        raise ValueError(f"{name}: stage dynamic coverage disagrees with manifest")
    mapped_bindings = []
    seen_review = set()
    seen_native = set()
    for binding_id, binding in enumerate(bindings):
        a = binding.get("a")
        b = binding.get("b")
        review_corner_index = binding.get("evidence_corner_index")
        if not isinstance(review_corner_index, int) or not 0 <= review_corner_index < 4:
            raise ValueError(f"{name}: invalid review corner at binding {binding_id}")
        review_key = (a, b, review_corner_index)
        if review_key in seen_review or review_key not in expected_dynamic:
            raise ValueError(f"{name}: duplicate or unexpected binding {review_key}")
        seen_review.add(review_key)
        if binding.get("word_index") != expected_dynamic[review_key]:
            raise ValueError(f"{name}: dynamic owner changed at {review_key}")
        if binding.get("evidence_corner") != REVIEW_CORNERS[review_corner_index]:
            raise ValueError(f"{name}: review corner label changed at {review_key}")
        native_corner_index = REVIEW_TO_NATIVE_CORNER[review_corner_index]
        if binding.get("native_corner_index") != native_corner_index:
            raise ValueError(f"{name}: native corner changed at {review_key}")
        decode_lane = REVIEW_TO_DECODE_LANE[review_corner_index]
        if binding.get("decode_lane") != decode_lane:
            raise ValueError(f"{name}: decode lane changed at {review_key}")
        cell_index = b * layout["columns"] + a
        native_key = (PRIMARY_TERRAIN_PATCH_ID, cell_index, native_corner_index)
        if native_key in seen_native:
            raise ValueError(f"{name}: duplicate native dynamic target {native_key}")
        seen_native.add(native_key)
        mapped_bindings.append({
            "binding_id": binding_id,
            "cell_index": cell_index,
            "corner_index": native_corner_index,
            "decode_lane": decode_lane,
            "patch_id": PRIMARY_TERRAIN_PATCH_ID,
            "review_a": a,
            "review_b": b,
            "review_corner": REVIEW_CORNERS[review_corner_index],
            "review_corner_index": review_corner_index,
            "word_index": binding["word_index"],
        })
    if seen_review != set(expected_dynamic):
        raise ValueError(f"{name}: dynamic bindings do not cover the stage one-to-one")

    cell_map_sha256 = sha256(canonical_bytes(cell_map))
    cell_corner_targets_sha256 = sha256(canonical_bytes(corner_targets))
    binding_map_sha256 = sha256(canonical_bytes(mapped_bindings))
    return {
        "cell_map": cell_map,
        "corner_index_contract": {
            "native_corner_order": ["P00", "P10", "P01", "P11"],
            "review_corner_order": list(REVIEW_CORNERS),
            "review_to_native_corner_index": list(REVIEW_TO_NATIVE_CORNER),
        },
        "course_id": dynamic["course_id"],
        "dynamic_bindings": mapped_bindings,
        "level": level_index,
        "mapping_hashes": {
            "cell_map_sha256": cell_map_sha256,
            "cell_corner_targets_sha256": cell_corner_targets_sha256,
            "dynamic_bindings_sha256": binding_map_sha256,
        },
        "name": name,
        "native_patch_contract": layout,
        "stage_artifact": manifest_record["artifact"],
        "stage_artifact_sha256": manifest_record["artifact_sha256"],
        "summary": {
            "dynamic_binding_count": len(mapped_bindings),
            "mapped_review_corner_count": len(corner_targets),
            "mapped_review_cell_count": len(cell_map),
            "unmapped_reserved_patch_cells": (
                layout["patch_cell_capacity"] - len(cell_map)
            ),
        },
    }


def build_payload(review_dir: Path = DEFAULT_REVIEW_DIR) -> dict:
    manifest_path = review_dir / "conversion_manifest.json"
    dynamic_path = review_dir / DYNAMIC_REVIEW_NAME
    manifest = load_approved_json(manifest_path, CONVERSION_MANIFEST_SHA256)
    dynamic_review = load_approved_json(dynamic_path, DYNAMIC_REVIEW_SHA256)
    manifest_levels, dynamic_levels = _validate_review_gates(
        manifest, dynamic_review
    )

    levels = []
    for name in ("practice", "beginner"):
        manifest_record = manifest_levels[name]
        stage_name = manifest_record.get("artifact")
        stage_hash = manifest_record.get("artifact_sha256")
        if not isinstance(stage_name, str) or not isinstance(stage_hash, str):
            raise ValueError(f"{name}: missing approved stage identity")
        dynamic = dynamic_levels[name]
        if dynamic.get("stage_artifact") != stage_name or dynamic.get(
            "stage_artifact_sha256"
        ) != stage_hash:
            raise ValueError(f"{name}: dynamic review targets another stage artifact")
        stage = load_approved_json(review_dir / stage_name, stage_hash)
        levels.append(_map_level(stage, dynamic, manifest_record))

    return {
        "format": FORMAT,
        "levels": levels,
        "production": {
            "asset_content_hash": None,
            "native_course_ready": False,
            "native_level_wired": False,
            "renderer_live_vertices_wired": False,
            "runtime_sidecar_ready": False,
            "status": "review_cell_identity_map_only",
        },
        "source": {
            "conversion_manifest": manifest_path.name,
            "conversion_manifest_sha256": CONVERSION_MANIFEST_SHA256,
            "dynamic_review_artifact": dynamic_path.name,
            "dynamic_review_sha256": DYNAMIC_REVIEW_SHA256,
        },
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--review-dir", type=Path, default=DEFAULT_REVIEW_DIR)
    parser.add_argument("--out", type=Path, default=DEFAULT_OUTPUT)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        payload = canonical_bytes(build_payload(args.review_dir))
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
