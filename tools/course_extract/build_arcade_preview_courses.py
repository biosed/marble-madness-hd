#!/usr/bin/env python3
"""Build ROM-free, compile-ready Practice and Beginner arcade previews.

The previews intentionally freeze reviewed dynamic corners and add estimated
gameplay/presentation metadata.  They are build artifacts, never production
course data, and every reviewed input is pinned by SHA-256.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from dataclasses import dataclass
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
DEFAULT_REVIEW_DIR = ROOT / "data" / "courses" / "review"

STAGE_FILES = {
    "practice": "arcade_practice.course-stage.json",
    "beginner": "arcade_beginner.course-stage.json",
}
STAGE_SHA256 = {
    "practice": "c945a0891eb9f9d8d5858f4cf89b5efdd411856d55fd6d8ddbf3fa608a9173eb",
    "beginner": "5ec9b576161f3f4678c19dcb42dce10abb437edd0a8b9101649a10153f973368",
}
NATIVE_MAP_FILE = "arcade_practice_beginner.native-map.json"
NATIVE_MAP_SHA256 = (
    "247d5e110d71a7adf74740315aa082c0404692bbd0d2111de7eda7495167481c"
)
DYNAMIC_FILE = "arcade_practice_beginner.dynamic.json"
DYNAMIC_SHA256 = (
    "9dbe5af4f8abadd022309229b89d7693ca42544e966fedb810e5a78b8a7a9029"
)

CELL_SIZE_Q = 64
ZERO_SENTINEL_Q = -131072
PATCH_ID = 0
PATCH_CELL_CORNERS_I32 = 1 << 3
FEATURE_EXPLICIT_WALLS = 1 << 1
FEATURE_CELL_CORNERS_I32 = 1 << 4
FEATURE_RENDER_MASKS = 1 << 5
FEATURE_ZERO_SENTINEL = 1 << 6
FEATURE_TERRAIN_RISERS = 1 << 7
FEATURE_WALL_COLLISION_BOXES = 1 << 8
FEATURE_ARCADE_TERRAIN_STEPS = 1 << 9
BASE_FEATURES = (
    FEATURE_CELL_CORNERS_I32 | FEATURE_RENDER_MASKS | FEATURE_ZERO_SENTINEL
)
REVIEW_TO_NATIVE_CORNER = (0, 1, 3, 2)
REVIEW_CORNERS = ("P00", "P10", "P11", "P01")

EXPECTED_MAPPING_HASHES = {
    "practice": {
        "cell_corner_targets_sha256": "0bc759cfee56b5593c696a55c1da2e831d37f4029343fcf188a079b4f8ec2dec",
        "cell_map_sha256": "602ea0bdcd07fb92cf4982bc7f5ebb01780f5c938b2ac07a547a30eb976aec12",
        "dynamic_bindings_sha256": "9cdabe76aed1d0eb9c4190a0c2e630534d68afac8021d6aaf8490d0c4587c9cd",
    },
    "beginner": {
        "cell_corner_targets_sha256": "e180623eca9ba9d0e53d74a57697237a730cf41b15c22830c313eaf4c9c86669",
        "cell_map_sha256": "8df4dea8d6be883e9848f64d5d80b73a7ab1910036a184b12255cf3de6d180ab",
        "dynamic_bindings_sha256": "1d5146fcc5b38d36205a8758e22e71763b2c00c0668307c16cad5ea2dae42b88",
    },
}
EXPECTED_TERRAIN_HASHES = {
    "practice": {
        "collision_masks_sha256": "6df5a9ae9b65d886df856d5c6f19daf6c0ebd12113c6159dad1dbf7bf5c52541",
        "dynamic_corner_bindings_sha256": "f3af1f58f0c03cd381d056138b7fbfd43c09e668c0ae67e1563b9962ecb732c4",
        "physical_corners_sha256": "f9367e434ff75ae842cc8ba6cf158f0752f7c8753d8570287f7b9984354f7a88",
        "render_candidate_masks_sha256": "fd80fad642a5a8240271d8e5c4938c722bc28cb91bbbf6e0d197d6646aab0ccd",
        "source_vertex_codes_sha256": "23eafa859c6cf411fa84aa17f15dd83a17d572fc9dc0acb016c2a06fa265bf01",
    },
    "beginner": {
        "collision_masks_sha256": "9d3db78b9676c65fcf38785243259651f0881b9c79a42d649e3713a3601488db",
        "dynamic_corner_bindings_sha256": "325fc054b599c65cbd107ad98ac1b38b8335b23bd3af00dba51424ee1e19ab67",
        "physical_corners_sha256": "da27e41129755f0153ce6c9a5990d01bc5385b6d20b61fc21918d5087c15e5ae",
        "render_candidate_masks_sha256": "9b0837b351abc00d2a06f85c275ff48d12d220476cd8f9cc94a4171015c5d122",
        "source_vertex_codes_sha256": "6b4899fe8f93872d89edbab20c843dcfcbe68605069f570e3b42728a265a48cc",
    },
}


@dataclass(frozen=True)
class PreviewSpec:
    course_id: int
    columns: int
    rows: int
    cell_count: int
    binding_count: int
    affected_cells: int
    state_count: int
    variant_count: int
    physical_states: dict[str, int]
    vector_kind: str
    vector_name: str
    start_q: tuple[int, int, int]
    approach_q: tuple[int, int, int]
    goal_q: tuple[int, int, int]
    goal_cell: tuple[int, int]
    goal_radius_q: int
    time_limit_seconds: int


SPECS = {
    "practice": PreviewSpec(
        1,
        101,
        101,
        3440,
        48,
        20,
        6,
        224,
        {"all_zero": 1667, "mixed_zero": 73, "nonzero": 1680, "unresolved_dynamic": 20},
        "resolved_state",
        "state_0",
        (1120, 1120, 0),
        (4832, 4000, -288),
        (4832, 4192, -348),
        (75, 65),
        218,
        60,
    ),
    "beginner": PreviewSpec(
        2,
        129,
        129,
        4644,
        80,
        30,
        7,
        668,
        {"all_zero": 2224, "mixed_zero": 49, "nonzero": 2341, "unresolved_dynamic": 30},
        "resolved_state",
        "state_0",
        (1760, 864, -48),
        (7136, 6880, -2144),
        (7136, 7008, -2144),
        (111, 109),
        115,
        60,
    ),
}

# Preview-only navigation through the frozen Beginner terrain.  Each point is
# the centre of a reviewed, visible, collidable cell.  The break between the
# two sections is intentional: the frozen snapshot has no connected deck from
# (85, 86) to (84, 91), but the latter deck is 1.5 world units lower and close
# enough for a controlled roll-off.  This remains an estimated gameplay route,
# not an arcade-authored checkpoint or timing claim.
BEGINNER_ROUTE_CELL_SECTIONS = (
    (
        (27, 13), (23, 15), (23, 17), (23, 23), (25, 24), (25, 25), (25, 32),
        (24, 33), (24, 34), (33, 34), (34, 35), (35, 35),
        (36, 36), (38, 36), (47, 41), (48, 47), (54, 52), (59, 52),
        (62, 55), (62, 64), (63, 65), (63, 67), (64, 68),
        (65, 68), (65, 62), (67, 60), (67, 59), (68, 59),
        (68, 65), (70, 67), (71, 67), (71, 65), (73, 63),
        (76, 63), (77, 64), (77, 69), (78, 70), (85, 70),
        (86, 71), (86, 85), (85, 86),
    ),
    (
        (84, 91), (83, 92), (83, 95), (87, 99), (89, 99),
        (90, 100), (100, 100), (104, 104), (109, 104),
        (111, 106), (111, 109),
    ),
)

# Preview-only navigation around the now-collidable Practice proxy bars. The
# straight start-to-goal segment crossed bar 4. These supported cell centres
# keep the test controller on the reviewed terrain without weakening a bar.
PRACTICE_ROUTE_CELLS = (
    (17, 17), (22, 22), (27, 22), (32, 22), (35, 24), (35, 30),
    (37, 35), (42, 40), (47, 45), (51, 50), (53, 55), (58, 56),
    (61, 61), (64, 65), (69, 65), (74, 65), (75, 65),
)

# The centerlines remain explicitly inferred.  The script/tag/box chain was
# independently reproduced from the pinned assembled-program evidence.
PRACTICE_PROXY_BARS = (
    (0x1DA22, 0x1A, (24, 12), (24, 16), (24, 12), (24, 16), 0, 2, 1, (0, 12, -32, 8)),
    (0x1DA3A, 0x1B, (12, 24), (16, 24), (12, 24), (16, 24), 0, 2, 0, (-32, 8, 0, 12)),
    (0x1DA52, 0x1C, (24, 16), (28, 16), (24, 16.5), (28, 16.5), -32, 3, 1, (-32, 8, -4, 8)),
    (0x1DA6A, 0x1D, (16, 24), (16, 28), (16.5, 24), (16.5, 28), -32, 3, 0, (-4, 8, -32, 8)),
    (0x1DA82, 0x1B, (24, 24), (28, 24), (24, 24), (28, 24), -96, 2, 0, (-32, 8, 0, 12)),
    (0x1DA9A, 0x1A, (24, 24), (24, 28), (24, 24), (24, 28), -96, 2, 1, (0, 12, -32, 8)),
    (0x1DAB2, 0x1B, (30, 24), (34, 24), (30, 24), (34, 24), -144, 2, 0, (-32, 8, 0, 12)),
    (0x1DACA, 0x1A, (24, 30), (24, 34), (24, 30), (24, 34), -144, 2, 1, (0, 12, -32, 8)),
    (0x1DAE2, 0x1F, (52, 36.5), (52, 47), (52, 37), (52, 47), -288, 2, 1, (0, 14, -84, 12)),
    (0x1DAFA, 0x1E, (36.25, 51), (48, 51), (36, 51), (48, 51), -288, 2, 0, (-94, 12, 0, 14)),
)


def canonical_bytes(value: object) -> bytes:
    return (
        json.dumps(value, ensure_ascii=True, separators=(",", ":"), sort_keys=True)
        + "\n"
    ).encode("ascii")


def sha256(raw: bytes) -> str:
    return hashlib.sha256(raw).hexdigest()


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


def require_nonproduction_output(path: Path) -> None:
    production_root = (ROOT / "data" / "courses").resolve()
    resolved = path.resolve()
    if resolved == production_root or resolved.is_relative_to(production_root):
        raise ValueError(
            f"arcade preview output must stay outside {production_root}: {path}"
        )


def _named_level(payload: dict, name: str, description: str) -> dict:
    levels = payload.get("levels")
    if not isinstance(levels, list):
        raise ValueError(f"{description} has no level list")
    matches = [value for value in levels if value.get("name") == name]
    if len(matches) != 1:
        raise ValueError(f"{description} needs exactly one {name} record")
    return matches[0]


def _validate_shared_sources(native_map: dict, dynamic: dict) -> None:
    if native_map.get("format") != "arcade-course-native-cell-map-review-v1":
        raise ValueError("unexpected native-map format")
    if native_map.get("source", {}).get("dynamic_review_sha256") != DYNAMIC_SHA256:
        raise ValueError("native map targets another dynamic review")
    if native_map.get("production") != {
        "asset_content_hash": None,
        "native_course_ready": False,
        "native_level_wired": False,
        "renderer_live_vertices_wired": False,
        "runtime_sidecar_ready": False,
        "status": "review_cell_identity_map_only",
    }:
        raise ValueError("native map no longer has its review-only gate")
    if dynamic.get("format") != "arcade-course-dynamic-sidecar-review-v3":
        raise ValueError("unexpected dynamic-review format")
    if dynamic.get("production") != {
        "arcade_stream_position_proved": True,
        "native_level_wired": False,
        "native_stream_position_wired": False,
        "renderer_live_vertices_wired": False,
        "status": "review_data_and_cpu_runtime_only",
    }:
        raise ValueError("dynamic review no longer has its unwired gate")


def _validate_level_sources(
    name: str, stage: dict, map_level: dict, dynamic_level: dict
) -> None:
    spec = SPECS[name]
    if stage.get("format") != "arcade-course-conversion-stage-v1":
        raise ValueError(f"unexpected {name} conversion-stage format")
    if stage.get("name") != name or stage.get("level") != spec.course_id - 1:
        raise ValueError(f"conversion stage is not {name}")
    if stage.get("source", {}).get("terrain_hashes") != EXPECTED_TERRAIN_HASHES[name]:
        raise ValueError(f"{name} terrain hashes changed")
    if stage.get("summary") != {
        "cell_count": spec.cell_count,
        "physical_states": spec.physical_states,
    }:
        raise ValueError(f"{name} stage summary changed")
    contract = stage.get("conversion_contract", {})
    if contract.get("native_geometry_mapping") != {
        "cell_anchor_q": "[a*64,b*64]",
        "cell_size_q": CELL_SIZE_Q,
        "height_delta_q": "(raw_height-0x4000)*8",
        "raw_zero_delta_q": ZERO_SENTINEL_Q,
        "status": "established_geometry_transform_with_chosen_affine_z_origin",
    }:
        raise ValueError(f"{name} geometry transform changed")
    if contract.get("marble_camera_collision_scale") is not None:
        raise ValueError(f"{name} scale unexpectedly became accepted")
    if stage.get("production", {}).get("native_course_ready") is not False:
        raise ValueError(f"{name} stage no longer has its blocked gate")
    stage_file = STAGE_FILES[name]
    stage_hash = STAGE_SHA256[name]
    for description, level in (("native map", map_level), ("dynamic review", dynamic_level)):
        if level.get("stage_artifact") != stage_file or level.get("stage_artifact_sha256") != stage_hash:
            raise ValueError(f"{description} targets another {name} stage")
    if map_level.get("mapping_hashes") != EXPECTED_MAPPING_HASHES[name]:
        raise ValueError(f"{name} mapping hashes changed")
    layout = map_level.get("native_patch_contract")
    if layout != {
        "cell_index_formula": "b*columns+a",
        "cell_index_order": "row_major_b_then_a",
        "cell_size_q": CELL_SIZE_Q,
        "columns": spec.columns,
        "origin_cell": [0, 0],
        "origin_xy_q": [0, 0],
        "patch_cell_capacity": spec.columns * spec.rows,
        "patch_id": PATCH_ID,
        "rows": spec.rows,
    }:
        raise ValueError(f"{name} native patch contract changed")
    if dynamic_level.get("summary") != {
        "affected_cells": spec.affected_cells,
        "binding_count": spec.binding_count,
        "state_count": spec.state_count,
        "variant_count": spec.variant_count,
    }:
        raise ValueError(f"{name} dynamic summary changed")


def _frozen_vector(name: str, dynamic_level: dict) -> tuple[list[int], list[int]]:
    if name == "practice":
        matches = [v for v in dynamic_level.get("resolved_states", []) if v.get("state") == 0]
        if len(matches) != 1:
            raise ValueError("Practice needs exactly one resolved state 0")
        vector = matches[0]
        if vector.get("words") != [0xF040] * 9 or vector.get("binding_deltas_q") != [0] * 48:
            raise ValueError("Practice frozen state 0 changed")
    else:
        matches = [v for v in dynamic_level.get("resolved_states", []) if v.get("state") == 0]
        if len(matches) != 1:
            raise ValueError("Beginner needs exactly one resolved state 0")
        vector = matches[0]
        deltas = vector.get("binding_deltas_q")
        if vector.get("words") != [
            0xEFC8, 0xF048, 0x6FC8, 0xF048,
            0x6FC8, 0xF048, 0x6FC8, 0x9A48,
            0xF048, 0x9A48, 0x9A48, 0x9A48,
        ]:
            raise ValueError("Beginner resolved state 0 words changed")
        if not isinstance(deltas, list) or len(deltas) != 80:
            raise ValueError("Beginner resolved state 0 delta count changed")
        if (deltas.count(-960) != 65 or deltas.count(-1312) != 8 or
                deltas.count(ZERO_SENTINEL_Q) != 7):
            raise ValueError("Beginner frozen state 0 changed")
    return list(vector["words"]), list(vector["binding_deltas_q"])


def _build_base_patch(name: str, stage: dict, map_level: dict) -> tuple[dict, dict]:
    spec = SPECS[name]
    cells = stage.get("cells")
    if not isinstance(cells, list) or len(cells) != spec.cell_count:
        raise ValueError(f"{name} stage cell count changed")
    by_coordinate: dict[tuple[int, int], dict] = {}
    for cell in cells:
        coordinate = (cell.get("a"), cell.get("b"))
        if not all(isinstance(value, int) for value in coordinate):
            raise ValueError(f"{name} contains a non-integer coordinate")
        if coordinate in by_coordinate:
            raise ValueError(f"duplicate {name} coordinate {coordinate}")
        by_coordinate[coordinate] = cell
    mapped = map_level.get("cell_map")
    if not isinstance(mapped, list) or len(mapped) != spec.cell_count:
        raise ValueError(f"{name} native cell-map count changed")
    mapped_coordinates = set()
    for item in mapped:
        a, b = item.get("review_a"), item.get("review_b")
        expected = {
            "cell_index": b * spec.columns + a,
            "patch_id": PATCH_ID,
            "review_a": a,
            "review_b": b,
        }
        if item != expected:
            raise ValueError(f"changed {name} native cell mapping at {(a, b)}")
        mapped_coordinates.add((a, b))
    if mapped_coordinates != set(by_coordinate):
        raise ValueError(f"{name} native map does not cover stage cells")

    cell_rows, corner_rows, render_rows = [], [], []
    for b in range(spec.rows):
        cell_row, corner_row, render_row = [], [], []
        for a in range(spec.columns):
            cell = by_coordinate.get((a, b))
            if cell is None:
                cell_row.append([0, 0, 0, 0])
                corner_row.append([ZERO_SENTINEL_Q] * 4)
                render_row.append(0)
                continue
            if cell.get("collision_triangle_mask") != 3:
                raise ValueError(f"{name} collision mask changed at {(a, b)}")
            review = cell.get("native_corner_deltas_q")
            if not isinstance(review, list) or len(review) != 4:
                raise ValueError(f"malformed {name} corners at {(a, b)}")
            native = [ZERO_SENTINEL_Q] * 4
            for review_index, native_index in enumerate(REVIEW_TO_NATIVE_CORNER):
                delta = review[review_index]
                if delta is not None and not isinstance(delta, int):
                    raise ValueError(f"non-integer {name} corner at {(a, b)}")
                native[native_index] = ZERO_SENTINEL_Q if delta is None else delta
            cell_row.append([0, 1, 3, 0])
            corner_row.append(native)
            render_row.append(3)
        cell_rows.append(cell_row)
        corner_rows.append(corner_row)
        render_rows.append(render_row)
    return {
        "cell_height_rows_q32": corner_rows,
        "cell_rows": cell_rows,
        "cell_size_q": CELL_SIZE_Q,
        "columns": spec.columns,
        "deck_thickness_q": 0,
        "flags": PATCH_CELL_CORNERS_I32,
        "height_rows_q": [[0] * (spec.columns + 1) for _ in range(spec.rows + 1)],
        "id": PATCH_ID,
        "layer": 0,
        "origin_q": [0, 0, 0],
        "render_triangle_rows": render_rows,
        "rows": spec.rows,
        "style_id": 1,
        "zero_sentinel_delta_q": ZERO_SENTINEL_Q,
    }, by_coordinate


def _materialize_dynamic(
    name: str,
    patch: dict,
    stage_by_coordinate: dict,
    map_level: dict,
    dynamic_level: dict,
    deltas: list[int],
) -> list[dict]:
    spec = SPECS[name]
    mapped = map_level.get("dynamic_bindings")
    reviewed = dynamic_level.get("bindings")
    if not isinstance(mapped, list) or len(mapped) != spec.binding_count:
        raise ValueError(f"{name} native dynamic binding count changed")
    if not isinstance(reviewed, list) or len(reviewed) != spec.binding_count:
        raise ValueError(f"{name} reviewed dynamic binding count changed")
    targets = set()
    provenance = []
    for binding_id, (native, review, replacement) in enumerate(zip(mapped, reviewed, deltas)):
        a, b = review.get("a"), review.get("b")
        review_corner = review.get("evidence_corner_index")
        if not isinstance(review_corner, int) or not 0 <= review_corner < 4:
            raise ValueError(f"invalid {name} reviewed corner at binding {binding_id}")
        expected = {
            "binding_id": binding_id,
            "cell_index": b * spec.columns + a,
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
            raise ValueError(f"native/review binding changed at {name} {binding_id}")
        owners = stage_by_coordinate[(a, b)]["dynamic_corner_word_indices"]
        if owners[review_corner] != review["word_index"]:
            raise ValueError(f"stage owner changed at {name} binding {binding_id}")
        target = (PATCH_ID, native["cell_index"], native["corner_index"])
        if target in targets:
            raise ValueError(f"duplicate {name} dynamic target {target}")
        targets.add(target)
        corners = patch["cell_height_rows_q32"][b][a]
        if corners[native["corner_index"]] != ZERO_SENTINEL_Q:
            raise ValueError(f"{name} dynamic base corner is not sentinel at {target}")
        # Frozen vectors are absolute resolved Q24.8 values.  In particular,
        # the raw-zero sentinel is preserved, never arithmetically offset.
        corners[native["corner_index"]] = replacement
        provenance.append(
            {
                "binding_id": binding_id,
                "replacement_q": replacement,
                "target": list(target),
            }
        )
    return provenance


def _practice_walls_and_provenance() -> tuple[list[dict], list[dict]]:
    walls, provenance = [], []
    for wall_id, record in enumerate(PRACTICE_PROXY_BARS):
        script, tag, inferred0, inferred1, snapped0, snapped1, z_q, flags, winding, box = record
        p0_q = [round(snapped0[0] * CELL_SIZE_Q), round(snapped0[1] * CELL_SIZE_Q)]
        p1_q = [round(snapped1[0] * CELL_SIZE_Q), round(snapped1[1] * CELL_SIZE_Q)]
        origin_x_q = round(inferred1[0] * CELL_SIZE_Q)
        origin_y_q = round(inferred1[1] * CELL_SIZE_Q)
        collision_box_q = [
            origin_x_q + box[0] * (CELL_SIZE_Q // 8),
            origin_y_q + box[2] * (CELL_SIZE_Q // 8),
            origin_x_q + box[1] * (CELL_SIZE_Q // 8),
            origin_y_q + box[3] * (CELL_SIZE_Q // 8),
        ]
        walls.append(
            {
                "bottom_q": [z_q, z_q],
                "collision_box_q": collision_box_q,
                "flags": flags,
                "id": wall_id,
                "p0_q": p0_q,
                "p1_q": p1_q,
                "patch_id": PATCH_ID,
                "region_id": 0,
                "top_q": [z_q + CELL_SIZE_Q, z_q + CELL_SIZE_Q],
                "type_id": 3,
                "winding": winding,
            }
        )
        provenance.append(
            {
                "collision_box_eighth_cells": list(box),
                "converted_wall_id": wall_id,
                "inferred_visual_centerline_cells": [list(inferred0), list(inferred1)],
                "mode": 1,
                "script_address": f"0x{script:05X}",
                "snapped_preview_centerline_cells": [list(snapped0), list(snapped1)],
                "source_tag": f"0x{tag:02X}",
                "vertical_extent_q": [z_q, z_q + CELL_SIZE_Q],
            }
        )
    return walls, provenance


def _cell_centre_route_position_q(patch: dict, a: int, b: int) -> list[int]:
    if not (0 <= a < patch["columns"] and 0 <= b < patch["rows"]):
        raise ValueError(f"estimated route cell {(a, b)} is outside the patch")
    cell = patch["cell_rows"][b][a]
    render_mask = patch["render_triangle_rows"][b][a]
    if cell[1] == 0 or cell[2] & 3 == 0 or render_mask == 0:
        raise ValueError(f"estimated route cell {(a, b)} has no visible support")
    heights = patch["cell_height_rows_q32"][b][a]
    if min(heights) == patch["zero_sentinel_delta_q"]:
        raise ValueError(f"estimated route cell {(a, b)} uses unresolved zero sentinel")
    # At the cell centre both canonical triangles meet on their diagonal.
    # Diagonal-0 joins corners 00/11; diagonal-1 joins corners 10/01.
    diagonal_heights = (
        (heights[1], heights[2]) if cell[2] & 4
        else (heights[0], heights[3])
    )
    if sum(diagonal_heights) % 2:
        raise ValueError(f"estimated route cell {(a, b)} has a fractional centre height")
    return [
        a * CELL_SIZE_Q + CELL_SIZE_Q // 2,
        b * CELL_SIZE_Q + CELL_SIZE_Q // 2,
        sum(diagonal_heights) // 2,
    ]


def _preview_route(name: str, patch: dict, spec: PreviewSpec) -> list[dict]:
    if name == "practice":
        positions = [
            _cell_centre_route_position_q(patch, a, b)
            for a, b in PRACTICE_ROUTE_CELLS
        ]
        if positions[0] != list(spec.start_q) or positions[-1] != list(spec.goal_q):
            raise ValueError("Practice navigation endpoints changed")
        radii = [32] * len(positions)
        radii[0] = 115
        radii[-1] = spec.goal_radius_q
    else:
        positions = [
            _cell_centre_route_position_q(patch, a, b)
            for section in BEGINNER_ROUTE_CELL_SECTIONS
            for a, b in section
        ]
        if positions[0] != list(spec.start_q) or positions[-1] != list(spec.goal_q):
            raise ValueError("Beginner navigation endpoints changed")
        radii = [32] * len(positions)
        radii[0] = 115
        radii[-1] = spec.goal_radius_q
    return [
        {
            "flags": ((1 if index == 0 else 0) |
                      (2 if index + 1 == len(positions) else 0)),
            "patch_id": 0,
            "position_q": position,
            "radius_q": radii[index],
            "region_id": 0,
        }
        for index, position in enumerate(positions)
    ]


def _build_course(
    name: str, stage: dict, map_level: dict, dynamic_level: dict
) -> tuple[dict, dict]:
    spec = SPECS[name]
    patch, stage_by_coordinate = _build_base_patch(name, stage, map_level)
    words, deltas = _frozen_vector(name, dynamic_level)
    binding_provenance = _materialize_dynamic(
        name, patch, stage_by_coordinate, map_level, dynamic_level, deltas
    )
    goal_a, goal_b = spec.goal_cell
    if patch["cell_rows"][goal_b][goal_a][1] != 1:
        raise ValueError(f"{name} estimated goal cell is not reviewed terrain")
    patch["cell_rows"][goal_b][goal_a][1] = 2
    walls, bar_provenance = (
        _practice_walls_and_provenance() if name == "practice" else ([], [])
    )
    route = _preview_route(name, patch, spec)
    heights = [
        value
        for row in patch["cell_height_rows_q32"]
        for corners in row
        for value in corners
    ]
    extra_z = [node["position_q"][2] for node in route]
    extra_z.extend(value for wall in walls for value in wall["bottom_q"] + wall["top_q"])
    minimum_z = min(heights + extra_z)
    maximum_z = max(heights + extra_z) + CELL_SIZE_Q
    course = {
        "anchors": [],
        "bounds_q": [0, 0, minimum_z, spec.columns * CELL_SIZE_Q, spec.rows * CELL_SIZE_Q, maximum_z],
        "course_id": spec.course_id,
        "feature_flags": (
            BASE_FEATURES |
            (FEATURE_EXPLICIT_WALLS if walls else 0) |
            (FEATURE_TERRAIN_RISERS if name == "practice" else 0) |
            (FEATURE_WALL_COLLISION_BOXES if walls else 0) |
            (FEATURE_ARCADE_TERRAIN_STEPS if name == "beginner" else 0)
        ),
        "format": "marble-course",
        "name": f"ARCADE {name.upper()} TERRAIN PREVIEW - ESTIMATED GAMEPLAY",
        "patches": [patch],
        "q_shift": 8,
        "route": route,
        "schema_major": 1,
        "schema_minor": 1,
        "symbol": f"arcade_preview_{name}",
        "types": [
            {"flags": 0, "id": 0, "material_id": 0, "name": "void", "render_style_id": 0, "wall_height_q": 0},
            {"flags": 3, "id": 1, "material_id": 0, "name": "preview_neutral_stone", "render_style_id": 1, "wall_height_q": 0},
            {"flags": 11, "id": 2, "material_id": 0, "name": "preview_estimated_goal", "render_style_id": 1, "wall_height_q": 0},
            {"flags": 64, "id": 3, "material_id": 3, "name": "preview_proxy_bar", "render_style_id": 4, "wall_height_q": 0},
        ],
        "walls": walls,
    }
    manifest_level = {
        "bar_proxy_count": len(walls),
        "bar_provenance": bar_provenance,
        "course_file": f"arcade_preview_{name}.course.json",
        "course_symbol": f"arcade_preview_{name}",
        "dynamic_binding_count": spec.binding_count,
        "dynamic_binding_replacements": binding_provenance,
        "estimated_gameplay": {
            "goal_cell": list(spec.goal_cell),
            "goal_radius_q": spec.goal_radius_q,
            "materials": "neutral preview stone/goal and proxy-bar presentation; not arcade-authored material proof",
            "route_positions_q": [node["position_q"] for node in route],
            "time_limit_seconds": spec.time_limit_seconds,
        },
        "frozen_dynamic_state": {
            "binding_deltas_q": deltas,
            "kind": spec.vector_kind,
            "name": spec.vector_name,
            "replacement_semantics": "absolute replacement of sentinel target; never addition",
            "words": words,
        },
        "known_gaps": [
            "route, goal, time limit, materials, fascia and marble scale are preview estimates",
            "dynamic cells are a static frozen snapshot",
            "mixed/raw-zero gameplay semantics are unresolved; sentinel filtering remains active",
        ],
        "physical_cell_count": spec.cell_count,
        "reserved_void_cell_count": spec.columns * spec.rows - spec.cell_count,
    }
    if name == "practice":
        manifest_level["known_gaps"].append(
            "two inferred visual bar centerlines are grid-snapped for compiler v1"
        )
    else:
        manifest_level["known_gaps"].append(
            "Beginner owner is frozen at reviewed B0; live B0-B6 scheduling and stream-out phase are absent"
        )
    return course, manifest_level


def build_outputs(review_dir: Path = DEFAULT_REVIEW_DIR) -> dict[str, dict]:
    native_map = load_approved_json(review_dir / NATIVE_MAP_FILE, NATIVE_MAP_SHA256)
    dynamic = load_approved_json(review_dir / DYNAMIC_FILE, DYNAMIC_SHA256)
    _validate_shared_sources(native_map, dynamic)
    courses, manifest_levels = {}, []
    for name in ("practice", "beginner"):
        stage = load_approved_json(review_dir / STAGE_FILES[name], STAGE_SHA256[name])
        map_level = _named_level(native_map, name, "native map")
        dynamic_level = _named_level(dynamic, name, "dynamic review")
        _validate_level_sources(name, stage, map_level, dynamic_level)
        course, manifest_level = _build_course(name, stage, map_level, dynamic_level)
        courses[name] = course
        manifest_levels.append(manifest_level)
    manifest = {
        "format": "arcade-preview-build-manifest-v1",
        "levels": manifest_levels,
        "presentation": "neutral original preview presentation only",
        "production": {
            "native_course_ready": False,
            "normal_course_registry_unchanged": True,
            "status": "clearly_labelled_build_only_playable_preview",
        },
        "source": {
            "bar_chain_assembled_cpu_sha256": "edc5baed1f5b3359bdae5485fbd3b5d32dc61d6bad074eb054fa1918427d644c",
            "bar_chain_status": "script/tag/box chain independently corroborated; visual centerlines inferred",
            "dynamic_review_artifact": DYNAMIC_FILE,
            "dynamic_review_sha256": DYNAMIC_SHA256,
            "mapping_hashes": EXPECTED_MAPPING_HASHES,
            "native_map_artifact": NATIVE_MAP_FILE,
            "native_map_sha256": NATIVE_MAP_SHA256,
            "stage_artifacts": STAGE_FILES,
            "stage_sha256": STAGE_SHA256,
            "terrain_hashes": EXPECTED_TERRAIN_HASHES,
        },
    }
    return {"practice": courses["practice"], "beginner": courses["beginner"], "manifest": manifest}


def output_paths(out_dir: Path) -> dict[str, Path]:
    return {
        "practice": out_dir / "arcade_preview_practice.course.json",
        "beginner": out_dir / "arcade_preview_beginner.course.json",
        "manifest": out_dir / "arcade_preview_manifest.json",
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--review-dir", type=Path, default=DEFAULT_REVIEW_DIR)
    parser.add_argument("--out-dir", type=Path, required=True)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        require_nonproduction_output(args.out_dir)
        outputs = build_outputs(args.review_dir)
        paths = output_paths(args.out_dir)
        encoded = {name: canonical_bytes(value) for name, value in outputs.items()}
        if args.check:
            stale = [str(paths[name]) for name, raw in encoded.items() if not paths[name].is_file() or paths[name].read_bytes() != raw]
            if stale:
                raise ValueError("arcade preview output is missing or stale: " + ", ".join(stale))
        else:
            args.out_dir.mkdir(parents=True, exist_ok=True)
            for name, raw in encoded.items():
                paths[name].write_bytes(raw)
    except (OSError, ValueError) as error:
        parser.error(str(error))
    for name in ("practice", "beginner", "manifest"):
        print(f"{paths[name]}: sha256={sha256(encoded[name])}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
