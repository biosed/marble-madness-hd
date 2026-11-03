#!/usr/bin/env python3
"""Strict deterministic compiler for ROM-free marble-course JSON v1.

The committed source is integer-only canonical JSON. Geometry uses signed
Q24.8 coordinates and the v1 grid pitch is exactly 64 quanta (0.25 world
units). Output is immutable C data using the sole ABI in src/native_course.h;
there is no runtime JSON or ROM dependency.
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from dataclasses import dataclass
from fractions import Fraction
from pathlib import Path
from typing import Any, Iterable, NoReturn, Sequence


FORMAT_NAME = "marble-course"
SCHEMA_MAJOR = 1
SCHEMA_MINOR = 0
SCHEMA_MINOR_EXTENDED = 1
Q_SHIFT = 8
CELL_SIZE_Q = 64
COURSE_MAGIC = 0x4D435253
MIN_UNDERPASS_CLEARANCE_Q = 384

# These values intentionally mirror src/native_course.h.
FEATURE_LAYERED_PATCHES = 1 << 0
FEATURE_EXPLICIT_WALLS = 1 << 1
FEATURE_SOLID_UNDERSIDE = 1 << 2
FEATURE_CELL_CORNERS = 1 << 3
FEATURE_CELL_CORNERS_I32 = 1 << 4
FEATURE_RENDER_MASKS = 1 << 5
FEATURE_ZERO_SENTINEL = 1 << 6
FEATURE_TERRAIN_RISERS = 1 << 7
FEATURE_WALL_COLLISION_BOXES = 1 << 8
FEATURE_ARCADE_TERRAIN_STEPS = 1 << 9
KNOWN_FEATURES = (
    FEATURE_LAYERED_PATCHES | FEATURE_EXPLICIT_WALLS |
    FEATURE_SOLID_UNDERSIDE | FEATURE_CELL_CORNERS |
    FEATURE_CELL_CORNERS_I32 | FEATURE_RENDER_MASKS |
    FEATURE_ZERO_SENTINEL | FEATURE_TERRAIN_RISERS |
    FEATURE_WALL_COLLISION_BOXES | FEATURE_ARCADE_TERRAIN_STEPS
)

TYPE_RENDER_TOP = 1 << 0
TYPE_TOP_COLLISION = 1 << 1
TYPE_LETHAL_ACID = 1 << 2
TYPE_GOAL = 1 << 3
TYPE_FALL_RESET = 1 << 4
TYPE_WALL_COLUMN = 1 << 5
TYPE_WALL_COLLISION = 1 << 6
KNOWN_TYPE_FLAGS = (
    TYPE_RENDER_TOP
    | TYPE_TOP_COLLISION
    | TYPE_LETHAL_ACID
    | TYPE_GOAL
    | TYPE_FALL_RESET
    | TYPE_WALL_COLUMN
    | TYPE_WALL_COLLISION
)

CELL_CHECKPOINT_SAFE = 1 << 0
CELL_RESPAWN_SAFE = 1 << 1
CELL_RAIL_WEST = 1 << 2
CELL_RAIL_EAST = 1 << 3
CELL_RAIL_SOUTH = 1 << 4
CELL_RAIL_NORTH = 1 << 5
CELL_ONE_WAY = 1 << 6
KNOWN_CELL_FLAGS = (
    CELL_CHECKPOINT_SAFE
    | CELL_RESPAWN_SAFE
    | CELL_RAIL_WEST
    | CELL_RAIL_EAST
    | CELL_RAIL_SOUTH
    | CELL_RAIL_NORTH
    | CELL_ONE_WAY
)

PATCH_SOLID_UNDERSIDE = 1 << 0
PATCH_NO_FASCIA = 1 << 1
PATCH_CELL_CORNERS = 1 << 2
PATCH_CELL_CORNERS_I32 = 1 << 3
KNOWN_PATCH_FLAGS = (
    PATCH_SOLID_UNDERSIDE | PATCH_NO_FASCIA | PATCH_CELL_CORNERS |
    PATCH_CELL_CORNERS_I32
)

WALL_TWO_SIDED = 1 << 0
WALL_COLLIDABLE = 1 << 1
KNOWN_WALL_FLAGS = WALL_TWO_SIDED | WALL_COLLIDABLE

ANCHOR_ALLOW_VOID = 1 << 0
ANCHOR_INACTIVE = 1 << 1
KNOWN_ANCHOR_FLAGS = ANCHOR_ALLOW_VOID | ANCHOR_INACTIVE
ANCHOR_KIND_COUNT = 9

ROUTE_START = 1 << 0
ROUTE_GOAL = 1 << 1
ROUTE_CHECKPOINT = 1 << 2
ROUTE_CAMERA_CUT = 1 << 3
KNOWN_ROUTE_FLAGS = ROUTE_START | ROUTE_GOAL | ROUTE_CHECKPOINT | ROUTE_CAMERA_CUT

TOPO_TRIANGLE_0 = 1 << 0
TOPO_TRIANGLE_1 = 1 << 1
TOPO_DIAGONAL_1 = 1 << 2
KNOWN_TOPOLOGY_BITS = TOPO_TRIANGLE_0 | TOPO_TRIANGLE_1 | TOPO_DIAGONAL_1

MAX_PATCHES = 64
MAX_PATCH_DIMENSION = 512
MAX_TOTAL_CELLS = 262_144
MAX_TOTAL_HEIGHTS = 300_000
MAX_TOTAL_CORNER_HEIGHTS = MAX_TOTAL_CELLS * 4
MAX_TYPES = 256
MAX_WALLS = 4_096
MAX_ANCHORS = 512
MAX_ROUTE_NODES = 4_096
MAX_ABS_COORD_Q = 1024 << Q_SHIFT

TOP_LEVEL_KEYS = (
    "anchors",
    "bounds_q",
    "course_id",
    "feature_flags",
    "format",
    "name",
    "patches",
    "q_shift",
    "route",
    "schema_major",
    "schema_minor",
    "symbol",
    "types",
    "walls",
)


class CourseError(ValueError):
    pass


def fail(path: str, message: str) -> NoReturn:
    raise CourseError(f"{path}: {message}")


def reject_float(text: str) -> NoReturn:
    raise CourseError(f"numeric value {text!r} is not an integer")


def reject_constant(text: str) -> NoReturn:
    raise CourseError(f"non-finite numeric constant {text!r} is forbidden")


def sorted_unique_object(pairs: list[tuple[str, Any]]) -> dict[str, Any]:
    keys = [key for key, _ in pairs]
    if len(set(keys)) != len(keys):
        duplicates = sorted({key for key in keys if keys.count(key) > 1})
        raise CourseError(f"duplicate JSON object key(s): {', '.join(duplicates)}")
    if keys != sorted(keys):
        raise CourseError(
            "JSON object keys must be lexicographically sorted: "
            f"got {keys}, expected {sorted(keys)}"
        )
    return dict(pairs)


def load_canonical_json(path: Path) -> dict[str, Any]:
    try:
        text = path.read_text(encoding="utf-8")
    except OSError as error:
        raise CourseError(f"cannot read {path}: {error}") from error
    try:
        value = json.loads(
            text,
            object_pairs_hook=sorted_unique_object,
            parse_float=reject_float,
            parse_constant=reject_constant,
        )
    except (json.JSONDecodeError, CourseError) as error:
        raise CourseError(f"{path}: {error}") from error
    if not isinstance(value, dict):
        fail("$", "top-level JSON value must be an object")
    return value


def expect_keys(value: Any, keys: Sequence[str], path: str) -> dict[str, Any]:
    if not isinstance(value, dict):
        fail(path, "expected an object")
    actual = tuple(value.keys())
    expected = tuple(keys)
    if actual != expected:
        missing = sorted(set(expected) - set(actual))
        unknown = sorted(set(actual) - set(expected))
        details: list[str] = []
        if missing:
            details.append(f"missing {missing}")
        if unknown:
            details.append(f"unknown {unknown}")
        if not details:
            details.append(f"wrong key order {actual}, expected {expected}")
        fail(path, "; ".join(details))
    return value


def expect_list(value: Any, path: str, maximum: int | None = None) -> list[Any]:
    if not isinstance(value, list):
        fail(path, "expected an array")
    if maximum is not None and len(value) > maximum:
        fail(path, f"contains {len(value)} entries; maximum is {maximum}")
    return value


def expect_int(
    value: Any,
    path: str,
    minimum: int | None = None,
    maximum: int | None = None,
) -> int:
    if isinstance(value, bool) or not isinstance(value, int):
        fail(path, "expected an integer")
    if minimum is not None and value < minimum:
        fail(path, f"{value} is below minimum {minimum}")
    if maximum is not None and value > maximum:
        fail(path, f"{value} exceeds maximum {maximum}")
    return value


def expect_ascii(value: Any, path: str, identifier: bool = False) -> str:
    if not isinstance(value, str) or not value:
        fail(path, "expected a non-empty string")
    try:
        value.encode("ascii")
    except UnicodeEncodeError:
        fail(path, "must contain ASCII characters only")
    if any(ord(ch) < 0x20 or ord(ch) > 0x7E for ch in value):
        fail(path, "contains a control or non-printable character")
    if identifier and re.fullmatch(r"[a-z][a-z0-9_]*", value) is None:
        fail(path, "must match [a-z][a-z0-9_]*")
    return value


def int_vector(
    value: Any,
    length: int,
    path: str,
    minimum: int | None = None,
    maximum: int | None = None,
) -> tuple[int, ...]:
    items = expect_list(value, path)
    if len(items) != length:
        fail(path, f"expected {length} integers, got {len(items)}")
    return tuple(
        expect_int(item, f"{path}[{index}]", minimum, maximum)
        for index, item in enumerate(items)
    )


@dataclass(frozen=True)
class TypeRecord:
    flags: int
    id: int
    material_id: int
    name: str
    render_style_id: int
    wall_height_q: int


@dataclass
class PatchRecord:
    cell_height_rows_q: list[list[tuple[int, int, int, int]]] | None
    cell_height_rows_q32: list[list[tuple[int, int, int, int]]] | None
    cell_rows: list[list[tuple[int, int, int, int]]]
    cell_size_q: int
    columns: int
    deck_thickness_q: int
    flags: int
    height_rows_q: list[list[int]]
    id: int
    layer: int
    origin_q: tuple[int, int, int]
    rows: int
    render_triangle_rows: list[list[int]] | None
    style_id: int
    zero_sentinel_delta_q: int | None
    height_offset: int = 0
    corner_height_offset: int = 0
    cell_offset: int = 0

    @property
    def x0(self) -> int:
        return self.origin_q[0]

    @property
    def y0(self) -> int:
        return self.origin_q[1]

    @property
    def x1(self) -> int:
        return self.x0 + self.columns * self.cell_size_q

    @property
    def y1(self) -> int:
        return self.y0 + self.rows * self.cell_size_q

@dataclass(frozen=True)
class WallRecord:
    bottom_q: tuple[int, int]
    collision_box_q: tuple[int, int, int, int] | None
    flags: int
    id: int
    p0_q: tuple[int, int]
    p1_q: tuple[int, int]
    patch_id: int
    region_id: int
    top_q: tuple[int, int]
    type_id: int
    winding: int


@dataclass(frozen=True)
class AnchorRecord:
    flags: int
    id: int
    kind: int
    params: tuple[int, int, int, int]
    patch_id: int
    position_q: tuple[int, int, int]
    region_id: int
    source_type: int
    yaw_turn_q: int


@dataclass(frozen=True)
class RouteRecord:
    flags: int
    patch_id: int
    position_q: tuple[int, int, int]
    radius_q: int
    region_id: int


@dataclass
class Course:
    anchors: list[AnchorRecord]
    bounds_q: tuple[int, int, int, int, int, int]
    course_id: int
    feature_flags: int
    name: str
    patches: list[PatchRecord]
    region_count: int
    route: list[RouteRecord]
    symbol: str
    types: list[TypeRecord]
    walls: list[WallRecord]
    schema_minor: int
    content_hash: int = 0


def parse_types(values: Any) -> list[TypeRecord]:
    records: list[TypeRecord] = []
    for index, raw in enumerate(expect_list(values, "$.types", MAX_TYPES)):
        path = f"$.types[{index}]"
        item = expect_keys(
            raw,
            ("flags", "id", "material_id", "name", "render_style_id", "wall_height_q"),
            path,
        )
        record = TypeRecord(
            flags=expect_int(item["flags"], f"{path}.flags", 0, 0xFFFFFFFF),
            id=expect_int(item["id"], f"{path}.id", 0, 0xFFFF),
            material_id=expect_int(item["material_id"], f"{path}.material_id", 0, 0xFFFF),
            name=expect_ascii(item["name"], f"{path}.name", identifier=True),
            render_style_id=expect_int(
                item["render_style_id"], f"{path}.render_style_id", 0, 0xFFFF
            ),
            wall_height_q=expect_int(
                item["wall_height_q"], f"{path}.wall_height_q", -32768, 32767
            ),
        )
        if record.id != index:
            fail(f"{path}.id", "type IDs must be dense, ordered, and equal their index")
        if record.flags & ~KNOWN_TYPE_FLAGS:
            fail(f"{path}.flags", "contains unknown v1 type flag bits")
        if record.flags & TYPE_WALL_COLUMN:
            needed = TYPE_WALL_COLLISION | TYPE_RENDER_TOP | TYPE_TOP_COLLISION
            if record.wall_height_q <= 0 or record.flags & needed != needed:
                fail(path, "wall-column types need positive height plus render/top/wall collision")
        elif record.wall_height_q != 0:
            fail(path, "only wall-column types may have wall_height_q")
        if record.flags & TYPE_GOAL and not record.flags & TYPE_TOP_COLLISION:
            fail(path, "goal types require top collision")
        records.append(record)
    if not records:
        fail("$.types", "at least canonical type 0 is required")
    void = records[0]
    if (
        void.name != "void"
        or void.flags != 0
        or void.material_id != 0
        or void.render_style_id != 0
        or void.wall_height_q != 0
    ):
        fail("$.types[0]", "canonical void must be named void with all semantics zero")
    return records


def validate_cell(
    raw: Any, path: str, types: list[TypeRecord]
) -> tuple[int, int, int, int]:
    region_id, type_id, topology, flags = int_vector(raw, 4, path)
    expect_int(region_id, f"{path}[0]", 0, 0xFFFE)
    expect_int(type_id, f"{path}[1]", 0, len(types) - 1)
    expect_int(topology, f"{path}[2]", 0, KNOWN_TOPOLOGY_BITS)
    expect_int(flags, f"{path}[3]", 0, 0xFFFF)
    if topology & ~KNOWN_TOPOLOGY_BITS:
        fail(f"{path}[2]", "contains unknown topology bits")
    if flags & ~KNOWN_CELL_FLAGS:
        fail(f"{path}[3]", "contains unknown v1 cell flag bits")
    triangles = topology & 3
    diagonal = bool(topology & TOPO_DIAGONAL_1)
    type_record = types[type_id]
    if type_id == 0:
        if (region_id, topology, flags) != (0, 0, 0):
            fail(path, "void cells must be exactly [0, 0, 0, 0]")
        return region_id, type_id, topology, flags
    if diagonal and triangles == 0:
        fail(path, "diagonal bit without an enabled triangle is invalid")
    renders_top = bool(type_record.flags & (TYPE_RENDER_TOP | TYPE_TOP_COLLISION))
    if renders_top != (triangles != 0):
        fail(path, "triangle mask must agree with render/top-collision type semantics")
    if type_record.flags & TYPE_WALL_COLUMN and triangles != 3:
        fail(path, "wall-column cells require both top triangles")
    if flags & (CELL_CHECKPOINT_SAFE | CELL_RESPAWN_SAFE):
        unsafe = TYPE_LETHAL_ACID | TYPE_FALL_RESET | TYPE_WALL_COLUMN
        if not type_record.flags & TYPE_TOP_COLLISION or type_record.flags & unsafe:
            fail(path, "checkpoint/respawn safety requires a nonlethal walkable top")
    return region_id, type_id, topology, flags


def triangle_indices(diagonal: int, subindex: int) -> tuple[int, int, int]:
    if diagonal == 0:
        return (0, 1, 3) if subindex == 0 else (0, 3, 2)
    return (0, 1, 2) if subindex == 0 else (1, 3, 2)


def validate_triangle_slope(
    heights: tuple[int, int, int, int], diagonal: int, subindex: int, path: str
) -> None:
    points = ((0, 0), (CELL_SIZE_Q, 0), (0, CELL_SIZE_Q), (CELL_SIZE_Q, CELL_SIZE_Q))
    i0, i1, i2 = triangle_indices(diagonal, subindex)
    ax, ay = points[i0]
    bx, by = points[i1]
    cx, cy = points[i2]
    az, bz, cz = heights[i0], heights[i1], heights[i2]
    ux, uy, uz = bx - ax, by - ay, bz - az
    vx, vy, vz = cx - ax, cy - ay, cz - az
    nx = uy * vz - uz * vy
    ny = uz * vx - ux * vz
    nz = ux * vy - uy * vx
    if nz <= 0 or 4 * (nx * nx + ny * ny) > 9 * nz * nz:
        fail(path, "enabled triangle exceeds the native 1.5 walkable-slope limit")


def patch_cell_heights(
    patch: PatchRecord, row: int, column: int
) -> tuple[int, int, int, int]:
    if patch.cell_height_rows_q32 is not None:
        return patch.cell_height_rows_q32[row][column]
    if patch.cell_height_rows_q is not None:
        return patch.cell_height_rows_q[row][column]
    return (
        patch.height_rows_q[row][column],
        patch.height_rows_q[row][column + 1],
        patch.height_rows_q[row + 1][column],
        patch.height_rows_q[row + 1][column + 1],
    )


def patch_render_mask(patch: PatchRecord, row: int, column: int) -> int:
    cell = patch.cell_rows[row][column]
    mask = (
        patch.render_triangle_rows[row][column]
        if patch.render_triangle_rows is not None else cell[2] & 3
    )
    if patch.zero_sentinel_delta_q is not None:
        heights = patch_cell_heights(patch, row, column)
        diagonal = 1 if cell[2] & TOPO_DIAGONAL_1 else 0
        for subindex in range(2):
            if mask & (1 << subindex):
                indices = triangle_indices(diagonal, subindex)
                if any(heights[index] == patch.zero_sentinel_delta_q
                       for index in indices):
                    mask &= ~(1 << subindex)
    return mask


def parse_patches(
    values: Any,
    bounds: tuple[int, int, int, int, int, int],
    types: list[TypeRecord],
) -> list[PatchRecord]:
    patches: list[PatchRecord] = []
    seen: set[int] = set()
    total_cells = 0
    total_heights = 0
    total_corner_heights = 0
    for index, raw in enumerate(expect_list(values, "$.patches", MAX_PATCHES)):
        path = f"$.patches[{index}]"
        has_cell_heights = isinstance(raw, dict) and "cell_height_rows_q" in raw
        has_cell_heights_i32 = (
            isinstance(raw, dict) and "cell_height_rows_q32" in raw
        )
        has_render_masks = (
            isinstance(raw, dict) and "render_triangle_rows" in raw
        )
        has_zero_sentinel = (
            isinstance(raw, dict) and "zero_sentinel_delta_q" in raw
        )
        keys = [
            "cell_rows", "cell_size_q", "columns", "deck_thickness_q",
            "flags", "height_rows_q", "id", "layer", "origin_q", "rows",
            "style_id",
        ]
        if has_cell_heights:
            keys.append("cell_height_rows_q")
        if has_cell_heights_i32:
            keys.append("cell_height_rows_q32")
        if has_render_masks:
            keys.append("render_triangle_rows")
        if has_zero_sentinel:
            keys.append("zero_sentinel_delta_q")
        keys = sorted(keys)
        item = expect_keys(
            raw,
            keys,
            path,
        )
        columns = expect_int(item["columns"], f"{path}.columns", 1, MAX_PATCH_DIMENSION)
        rows = expect_int(item["rows"], f"{path}.rows", 1, MAX_PATCH_DIMENSION)
        cell_size_q = expect_int(item["cell_size_q"], f"{path}.cell_size_q")
        if cell_size_q != CELL_SIZE_Q:
            fail(f"{path}.cell_size_q", f"v1 requires exactly {CELL_SIZE_Q}")
        patch_id = expect_int(item["id"], f"{path}.id", 0, 0xFFFFFFFE)
        if patch_id in seen:
            fail(f"{path}.id", f"duplicate patch ID {patch_id}")
        seen.add(patch_id)
        flags = expect_int(item["flags"], f"{path}.flags", 0, 0xFFFF)
        if flags & ~KNOWN_PATCH_FLAGS:
            fail(f"{path}.flags", "contains unknown v1 patch flag bits")
        if has_cell_heights and has_cell_heights_i32:
            fail(path, "int16 and int32 independent corners are mutually exclusive")
        if bool(flags & PATCH_CELL_CORNERS) != has_cell_heights or \
                bool(flags & PATCH_CELL_CORNERS_I32) != has_cell_heights_i32:
            fail(
                path,
                "corner patch flags must exactly match their corner arrays",
            )
        if has_zero_sentinel != has_cell_heights_i32:
            fail(path, "zero_sentinel_delta_q is required exactly for int32 corners")
        if has_render_masks != has_cell_heights_i32:
            fail(path, "render_triangle_rows is required exactly for int32 corners")
        thickness = expect_int(
            item["deck_thickness_q"], f"{path}.deck_thickness_q", 0, 0xFFFF
        )
        if flags & PATCH_SOLID_UNDERSIDE and thickness == 0:
            fail(path, "solid underside requires nonzero deck_thickness_q")
        origin = int_vector(
            item["origin_q"], 3, f"{path}.origin_q", -MAX_ABS_COORD_Q, MAX_ABS_COORD_Q
        )
        if origin[0] % CELL_SIZE_Q or origin[1] % CELL_SIZE_Q:
            fail(f"{path}.origin_q", "v1 patch X/Y origins must be grid-snapped")

        raw_heights = expect_list(item["height_rows_q"], f"{path}.height_rows_q")
        if len(raw_heights) != rows + 1:
            fail(f"{path}.height_rows_q", f"expected {rows + 1} rows")
        height_rows: list[list[int]] = []
        for row_index, raw_row in enumerate(raw_heights):
            row_path = f"{path}.height_rows_q[{row_index}]"
            values_row = expect_list(raw_row, row_path)
            if len(values_row) != columns + 1:
                fail(row_path, f"expected {columns + 1} values")
            height_rows.append(
                [
                    expect_int(value, f"{row_path}[{column}]", -32768, 32767)
                    for column, value in enumerate(values_row)
                ]
            )

        raw_cells = expect_list(item["cell_rows"], f"{path}.cell_rows")
        if len(raw_cells) != rows:
            fail(f"{path}.cell_rows", f"expected {rows} rows")
        cell_rows: list[list[tuple[int, int, int, int]]] = []
        for row_index, raw_row in enumerate(raw_cells):
            row_path = f"{path}.cell_rows[{row_index}]"
            values_row = expect_list(raw_row, row_path)
            if len(values_row) != columns:
                fail(row_path, f"expected {columns} cells")
            cell_rows.append(
                [
                    validate_cell(cell, f"{row_path}[{column}]", types)
                    for column, cell in enumerate(values_row)
                ]
            )

        cell_height_rows: list[list[tuple[int, int, int, int]]] | None = None
        if has_cell_heights:
            raw_corner_rows = expect_list(
                item["cell_height_rows_q"], f"{path}.cell_height_rows_q"
            )
            if len(raw_corner_rows) != rows:
                fail(f"{path}.cell_height_rows_q", f"expected {rows} rows")
            cell_height_rows = []
            for row_index, raw_row in enumerate(raw_corner_rows):
                row_path = f"{path}.cell_height_rows_q[{row_index}]"
                values_row = expect_list(raw_row, row_path)
                if len(values_row) != columns:
                    fail(row_path, f"expected {columns} cells")
                cell_height_rows.append(
                    [
                        int_vector(
                            value,
                            4,
                            f"{row_path}[{column}]",
                            -32768,
                            32767,
                        )
                        for column, value in enumerate(values_row)
                    ]
                )

        cell_height_rows_i32: list[list[tuple[int, int, int, int]]] | None = None
        if has_cell_heights_i32:
            raw_corner_rows = expect_list(
                item["cell_height_rows_q32"], f"{path}.cell_height_rows_q32"
            )
            if len(raw_corner_rows) != rows:
                fail(f"{path}.cell_height_rows_q32", f"expected {rows} rows")
            cell_height_rows_i32 = []
            for row_index, raw_row in enumerate(raw_corner_rows):
                row_path = f"{path}.cell_height_rows_q32[{row_index}]"
                values_row = expect_list(raw_row, row_path)
                if len(values_row) != columns:
                    fail(row_path, f"expected {columns} cells")
                cell_height_rows_i32.append(
                    [
                        int_vector(value, 4, f"{row_path}[{column}]",
                                   -0x80000000, 0x7FFFFFFF)
                        for column, value in enumerate(values_row)
                    ]
                )

        render_triangle_rows: list[list[int]] | None = None
        if has_render_masks:
            raw_render_rows = expect_list(
                item["render_triangle_rows"], f"{path}.render_triangle_rows"
            )
            if len(raw_render_rows) != rows:
                fail(f"{path}.render_triangle_rows", f"expected {rows} rows")
            render_triangle_rows = []
            for row_index, raw_row in enumerate(raw_render_rows):
                row_path = f"{path}.render_triangle_rows[{row_index}]"
                values_row = expect_list(raw_row, row_path)
                if len(values_row) != columns:
                    fail(row_path, f"expected {columns} masks")
                render_triangle_rows.append([
                    expect_int(value, f"{row_path}[{column}]", 0, 3)
                    for column, value in enumerate(values_row)
                ])
            for row_index, row_values in enumerate(render_triangle_rows):
                for column, render_mask in enumerate(row_values):
                    physics_mask = cell_rows[row_index][column][2] & 3
                    if render_mask & ~physics_mask:
                        fail(f"{path}.render_triangle_rows[{row_index}][{column}]",
                             "render mask must be a subset of the physics mask")

        patch = PatchRecord(
            cell_height_rows_q=cell_height_rows,
            cell_height_rows_q32=cell_height_rows_i32,
            cell_rows=cell_rows,
            cell_size_q=cell_size_q,
            columns=columns,
            deck_thickness_q=thickness,
            flags=flags,
            height_rows_q=height_rows,
            id=patch_id,
            layer=expect_int(item["layer"], f"{path}.layer", -32768, 32767),
            origin_q=(origin[0], origin[1], origin[2]),
            rows=rows,
            render_triangle_rows=render_triangle_rows,
            style_id=expect_int(item["style_id"], f"{path}.style_id", 0, 0xFFFF),
            zero_sentinel_delta_q=(
                expect_int(item["zero_sentinel_delta_q"],
                           f"{path}.zero_sentinel_delta_q",
                           -0x80000000, 0x7FFFFFFF)
                if has_zero_sentinel else None
            ),
        )
        if patch.x0 < bounds[0] or patch.y0 < bounds[1] or patch.x1 > bounds[3] or patch.y1 > bounds[4]:
            fail(path, "patch XY extent lies outside course bounds")
        for row_index, row_values in enumerate(height_rows):
            for column, delta_q in enumerate(row_values):
                if flags & PATCH_CELL_CORNERS_I32:
                    continue
                top_z = origin[2] + delta_q
                if top_z < bounds[2] or top_z > bounds[5]:
                    fail(f"{path}.height_rows_q[{row_index}][{column}]", "top lies outside Z bounds")
                if flags & PATCH_SOLID_UNDERSIDE and top_z - thickness < bounds[2]:
                    fail(f"{path}.height_rows_q[{row_index}][{column}]", "underside lies below Z bounds")
        for row_index, row_cells in enumerate(cell_rows):
            for column, cell in enumerate(row_cells):
                corners = patch_cell_heights(patch, row_index, column)
                for corner_index, delta_q in enumerate(corners):
                    top_z = origin[2] + delta_q
                    if top_z < bounds[2] or top_z > bounds[5]:
                        fail(
                            f"{path}.cell_rows[{row_index}][{column}]",
                            f"corner {corner_index} lies outside Z bounds",
                        )
                    if (flags & PATCH_SOLID_UNDERSIDE and
                            top_z - thickness < bounds[2]):
                        fail(
                            f"{path}.cell_rows[{row_index}][{column}]",
                            f"corner {corner_index} underside lies below Z bounds",
                        )
                triangles = cell[2] & 3
                diagonal = 1 if cell[2] & TOPO_DIAGONAL_1 else 0
                for subindex in range(2):
                    if (triangles & (1 << subindex) and
                            cell_height_rows is None and
                            cell_height_rows_i32 is None):
                        validate_triangle_slope(
                            corners,
                            diagonal,
                            subindex,
                            f"{path}.cell_rows[{row_index}][{column}]",
                        )
                wall_height = types[cell[1]].wall_height_q
                if wall_height and origin[2] + max(corners) + wall_height > bounds[5]:
                    fail(f"{path}.cell_rows[{row_index}][{column}]", "wall-column top exceeds Z bounds")
        cell_count = columns * rows
        height_count = (columns + 1) * (rows + 1)
        corner_height_count = (
            cell_count * 4 if has_cell_heights or has_cell_heights_i32 else 0
        )
        total_cells += cell_count
        total_heights += height_count
        total_corner_heights += corner_height_count
        if total_cells > MAX_TOTAL_CELLS:
            fail("$.patches", f"total cell count exceeds {MAX_TOTAL_CELLS}")
        if total_heights > MAX_TOTAL_HEIGHTS:
            fail("$.patches", f"total height count exceeds {MAX_TOTAL_HEIGHTS}")
        if total_corner_heights > MAX_TOTAL_CORNER_HEIGHTS:
            fail(
                "$.patches",
                f"total independent corner height count exceeds {MAX_TOTAL_CORNER_HEIGHTS}",
            )
        patches.append(patch)
    if not patches:
        fail("$.patches", "at least one sparse patch is required")
    height_offset = 0
    corner_height_offset = 0
    corner_height_offset_i32 = 0
    cell_offset = 0
    for patch in patches:
        patch.height_offset = height_offset
        patch.corner_height_offset = (
            corner_height_offset_i32
            if patch.cell_height_rows_q32 is not None
            else corner_height_offset
        )
        patch.cell_offset = cell_offset
        height_offset += (patch.columns + 1) * (patch.rows + 1)
        if patch.cell_height_rows_q is not None:
            corner_height_offset += patch.columns * patch.rows * 4
        if patch.cell_height_rows_q32 is not None:
            corner_height_offset_i32 += patch.columns * patch.rows * 4
        cell_offset += patch.columns * patch.rows
    return patches


def ranges_overlap(a0: int, a1: int, b0: int, b1: int) -> bool:
    return max(a0, b0) < min(a1, b1)


def cell_height_range(
    patch: PatchRecord,
    row: int,
    column: int,
    types: list[TypeRecord],
) -> tuple[int, int] | None:
    cell = patch.cell_rows[row][column]
    if cell[2] & 3 == 0:
        return None
    raise_q = (
        types[cell[1]].wall_height_q
        if types[cell[1]].flags & TYPE_WALL_COLUMN
        else 0
    )
    values = tuple(
        patch.origin_q[2] + height + raise_q
        for height in patch_cell_heights(patch, row, column)
    )
    return min(values), max(values)


def validate_patch_overlaps(
    patches: list[PatchRecord], types: list[TypeRecord]
) -> None:
    for left_index, left in enumerate(patches):
        for right in patches[left_index + 1 :]:
            if not (
                ranges_overlap(left.x0, left.x1, right.x0, right.x1)
                and ranges_overlap(left.y0, left.y1, right.y0, right.y1)
            ):
                continue
            min_x = max(left.x0, right.x0)
            min_y = max(left.y0, right.y0)
            max_x = min(left.x1, right.x1)
            max_y = min(left.y1, right.y1)
            if left.layer == right.layer:
                for y_q in range(min_y, max_y, CELL_SIZE_Q):
                    for x_q in range(min_x, max_x, CELL_SIZE_Q):
                        left_column = (x_q - left.x0) // CELL_SIZE_Q
                        left_row = (y_q - left.y0) // CELL_SIZE_Q
                        right_column = (x_q - right.x0) // CELL_SIZE_Q
                        right_row = (y_q - right.y0) // CELL_SIZE_Q
                        if (
                            left.cell_rows[left_row][left_column][2] & 3
                            and right.cell_rows[right_row][right_column][2] & 3
                        ):
                            fail(
                                "$.patches",
                                f"patches {left.id} and {right.id} have occupied "
                                f"overlap on layer {left.layer}",
                            )
                continue
            lower, upper = (
                (left, right) if left.layer < right.layer else (right, left)
            )
            for y_q in range(min_y, max_y, CELL_SIZE_Q):
                for x_q in range(min_x, max_x, CELL_SIZE_Q):
                    lower_column = (x_q - lower.x0) // CELL_SIZE_Q
                    lower_row = (y_q - lower.y0) // CELL_SIZE_Q
                    upper_column = (x_q - upper.x0) // CELL_SIZE_Q
                    upper_row = (y_q - upper.y0) // CELL_SIZE_Q
                    lower_range = cell_height_range(
                        lower, lower_row, lower_column, types
                    )
                    upper_range = cell_height_range(
                        upper, upper_row, upper_column, types
                    )
                    if lower_range is None or upper_range is None:
                        continue
                    upper_underside = upper_range[0] - upper.deck_thickness_q
                    if upper_underside - lower_range[1] < MIN_UNDERPASS_CLEARANCE_Q:
                        fail(
                            "$.patches",
                            f"layer-ordered patches {lower.id} and {upper.id} "
                            f"have less than {MIN_UNDERPASS_CLEARANCE_Q} quanta "
                            f"of clearance at cell origin ({x_q}, {y_q})",
                        )


def patch_contains_xy(patch: PatchRecord, position: tuple[int, int, int]) -> bool:
    return patch.x0 <= position[0] <= patch.x1 and patch.y0 <= position[1] <= patch.y1


def point_cell(
    patch: PatchRecord, x_q: int, y_q: int
) -> tuple[tuple[int, int, int, int], int, int, int, int] | None:
    if not patch_contains_xy(patch, (x_q, y_q, 0)):
        return None
    column = min((x_q - patch.x0) // CELL_SIZE_Q, patch.columns - 1)
    row = min((y_q - patch.y0) // CELL_SIZE_Q, patch.rows - 1)
    local_x = x_q - (patch.x0 + column * CELL_SIZE_Q)
    local_y = y_q - (patch.y0 + row * CELL_SIZE_Q)
    return patch.cell_rows[row][column], row, column, local_x, local_y


def point_subindices(topology: int, local_x: int, local_y: int) -> list[int]:
    triangles = topology & 3
    if topology & TOPO_DIAGONAL_1:
        candidates = []
        if local_x + local_y <= CELL_SIZE_Q:
            candidates.append(0)
        if local_x + local_y >= CELL_SIZE_Q:
            candidates.append(1)
    else:
        candidates = []
        if local_y <= local_x:
            candidates.append(0)
        if local_y >= local_x:
            candidates.append(1)
    return [subindex for subindex in candidates if triangles & (1 << subindex)]


def point_height(
    patch: PatchRecord, row: int, column: int, local_x: int, local_y: int, subindex: int
) -> Fraction:
    heights = patch_cell_heights(patch, row, column)
    points = (
        (0, 0, heights[0]),
        (CELL_SIZE_Q, 0, heights[1]),
        (0, CELL_SIZE_Q, heights[2]),
        (CELL_SIZE_Q, CELL_SIZE_Q, heights[3]),
    )
    diagonal = 1 if patch.cell_rows[row][column][2] & TOPO_DIAGONAL_1 else 0
    i0, i1, i2 = triangle_indices(diagonal, subindex)
    ax, ay, az = points[i0]
    bx, by, bz = points[i1]
    cx, cy, cz = points[i2]
    denominator = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy)
    wa = Fraction((by - cy) * (local_x - cx) + (cx - bx) * (local_y - cy), denominator)
    wb = Fraction((cy - ay) * (local_x - cx) + (ax - cx) * (local_y - cy), denominator)
    wc = 1 - wa - wb
    return patch.origin_q[2] + wa * az + wb * bz + wc * cz


def parse_walls(
    values: Any,
    patches: dict[int, PatchRecord],
    types: list[TypeRecord],
    bounds: tuple[int, ...],
    collision_boxes_required: bool,
) -> list[WallRecord]:
    walls: list[WallRecord] = []
    previous_id = -1
    for index, raw in enumerate(expect_list(values, "$.walls", MAX_WALLS)):
        path = f"$.walls[{index}]"
        keys = (
            "bottom_q", "collision_box_q", "flags", "id", "p0_q", "p1_q",
            "patch_id", "region_id", "top_q", "type_id", "winding",
        ) if collision_boxes_required else (
            "bottom_q", "flags", "id", "p0_q", "p1_q", "patch_id",
            "region_id", "top_q", "type_id", "winding",
        )
        item = expect_keys(raw, keys, path)
        wall_id = expect_int(item["id"], f"{path}.id", 0, 0xFFFFFFFE)
        if wall_id <= previous_id:
            fail(f"{path}.id", "wall IDs must be unique and strictly increasing")
        previous_id = wall_id
        patch_id = expect_int(item["patch_id"], f"{path}.patch_id", 0, 0xFFFFFFFE)
        if patch_id not in patches:
            fail(f"{path}.patch_id", f"unknown patch ID {patch_id}")
        patch = patches[patch_id]
        p0 = int_vector(item["p0_q"], 2, f"{path}.p0_q", -MAX_ABS_COORD_Q, MAX_ABS_COORD_Q)
        p1 = int_vector(item["p1_q"], 2, f"{path}.p1_q", -MAX_ABS_COORD_Q, MAX_ABS_COORD_Q)
        if p0 == p1:
            fail(path, "wall endpoints must differ")
        if collision_boxes_required and not (
            (p0[0] == p1[0]) != (p0[1] == p1[1])
        ):
            fail(path, "box-backed wall segments must be axis-aligned")
        for label, point in (("p0_q", p0), ("p1_q", p1)):
            if not (patch.x0 <= point[0] <= patch.x1 and patch.y0 <= point[1] <= patch.y1):
                fail(f"{path}.{label}", "endpoint lies outside its patch")
        bottom = int_vector(item["bottom_q"], 2, f"{path}.bottom_q", bounds[2], bounds[5])
        top = int_vector(item["top_q"], 2, f"{path}.top_q", bounds[2], bounds[5])
        if top[0] <= bottom[0] or top[1] <= bottom[1]:
            fail(path, "wall top must exceed bottom at both endpoints")
        type_id = expect_int(item["type_id"], f"{path}.type_id", 0, len(types) - 1)
        if not types[type_id].flags & TYPE_WALL_COLLISION:
            fail(f"{path}.type_id", "explicit walls require a wall-collision type")
        flags = expect_int(item["flags"], f"{path}.flags", 0, 0xFFFF)
        if flags & ~KNOWN_WALL_FLAGS:
            fail(f"{path}.flags", "contains unknown wall flag bits")
        collision_box = None
        if collision_boxes_required:
            raw_box = int_vector(
                item["collision_box_q"], 4, f"{path}.collision_box_q",
                -MAX_ABS_COORD_Q, MAX_ABS_COORD_Q,
            )
            if raw_box[0] >= raw_box[2] or raw_box[1] >= raw_box[3]:
                fail(f"{path}.collision_box_q", "minimums must be below maximums")
            if not (
                patch.x0 <= raw_box[0] < raw_box[2] <= patch.x1 and
                patch.y0 <= raw_box[1] < raw_box[3] <= patch.y1
            ):
                fail(f"{path}.collision_box_q", "box lies outside its patch")
            collision_box = (
                raw_box[0], raw_box[1], raw_box[2], raw_box[3]
            )
        walls.append(
            WallRecord(
                bottom_q=(bottom[0], bottom[1]),
                collision_box_q=collision_box,
                flags=flags,
                id=wall_id,
                p0_q=(p0[0], p0[1]),
                p1_q=(p1[0], p1[1]),
                patch_id=patch_id,
                region_id=expect_int(item["region_id"], f"{path}.region_id", 0, 0xFFFE),
                top_q=(top[0], top[1]),
                type_id=type_id,
                winding=expect_int(item["winding"], f"{path}.winding", 0, 1),
            )
        )
    return walls


def parse_anchors(
    values: Any, patches: dict[int, PatchRecord], bounds: tuple[int, ...]
) -> list[AnchorRecord]:
    anchors: list[AnchorRecord] = []
    seen: set[int] = set()
    for index, raw in enumerate(expect_list(values, "$.anchors", MAX_ANCHORS)):
        path = f"$.anchors[{index}]"
        item = expect_keys(
            raw,
            ("flags", "id", "kind", "params", "patch_id", "position_q", "region_id", "source_type", "yaw_turn_q"),
            path,
        )
        anchor_id = expect_int(item["id"], f"{path}.id", 0, 0xFFFFFFFE)
        if anchor_id in seen:
            fail(f"{path}.id", f"duplicate anchor ID {anchor_id}")
        seen.add(anchor_id)
        patch_id = expect_int(item["patch_id"], f"{path}.patch_id", 0, 0xFFFFFFFE)
        if patch_id not in patches:
            fail(f"{path}.patch_id", f"unknown patch ID {patch_id}")
        position = int_vector(
            item["position_q"], 3, f"{path}.position_q", -MAX_ABS_COORD_Q, MAX_ABS_COORD_Q
        )
        if not (
            bounds[0] <= position[0] <= bounds[3]
            and bounds[1] <= position[1] <= bounds[4]
            and bounds[2] <= position[2] <= bounds[5]
        ):
            fail(f"{path}.position_q", "anchor lies outside course bounds")
        patch = patches[patch_id]
        if not patch_contains_xy(patch, (position[0], position[1], position[2])):
            fail(f"{path}.position_q", "anchor XY lies outside its patch")
        flags = expect_int(item["flags"], f"{path}.flags", 0, 0xFFFF)
        if flags & ~KNOWN_ANCHOR_FLAGS:
            fail(f"{path}.flags", "contains unknown anchor flag bits")
        kind = expect_int(item["kind"], f"{path}.kind", 0, ANCHOR_KIND_COUNT - 1)
        if kind == 0 and not flags & ANCHOR_INACTIVE:
            fail(f"{path}.kind", "UNKNOWN anchors must carry ANCHOR_INACTIVE")
        region_id = expect_int(item["region_id"], f"{path}.region_id", 0, 0xFFFE)
        hit = point_cell(patch, position[0], position[1])
        if hit is not None:
            cell, _, _, local_x, local_y = hit
            supported = bool(point_subindices(cell[2], local_x, local_y))
            if not supported and not flags & ANCHOR_ALLOW_VOID:
                fail(f"{path}.position_q", "anchor is over void without ALLOW_VOID")
            if supported and cell[0] != region_id:
                fail(f"{path}.region_id", "does not match the supporting cell region")
        anchors.append(
            AnchorRecord(
                flags=flags,
                id=anchor_id,
                kind=kind,
                params=tuple(int_vector(item["params"], 4, f"{path}.params", -0x80000000, 0x7FFFFFFF)),
                patch_id=patch_id,
                position_q=(position[0], position[1], position[2]),
                region_id=region_id,
                source_type=expect_int(item["source_type"], f"{path}.source_type", 0, 0xFFFF),
                yaw_turn_q=expect_int(item["yaw_turn_q"], f"{path}.yaw_turn_q", 0, 0xFFFF),
            )
        )
    return anchors


def parse_route(
    values: Any,
    patches: dict[int, PatchRecord],
    types: list[TypeRecord],
    bounds: tuple[int, ...],
) -> list[RouteRecord]:
    route: list[RouteRecord] = []
    for index, raw in enumerate(expect_list(values, "$.route", MAX_ROUTE_NODES)):
        path = f"$.route[{index}]"
        item = expect_keys(raw, ("flags", "patch_id", "position_q", "radius_q", "region_id"), path)
        flags = expect_int(item["flags"], f"{path}.flags", 0, 0xFFFF)
        if flags & ~KNOWN_ROUTE_FLAGS:
            fail(f"{path}.flags", "contains unknown route flag bits")
        patch_id = expect_int(item["patch_id"], f"{path}.patch_id", 0, 0xFFFFFFFE)
        if patch_id not in patches:
            fail(f"{path}.patch_id", f"unknown patch ID {patch_id}")
        position = int_vector(
            item["position_q"], 3, f"{path}.position_q", -MAX_ABS_COORD_Q, MAX_ABS_COORD_Q
        )
        if not (
            bounds[0] <= position[0] <= bounds[3]
            and bounds[1] <= position[1] <= bounds[4]
            and bounds[2] <= position[2] <= bounds[5]
        ):
            fail(f"{path}.position_q", "route node lies outside course bounds")
        patch = patches[patch_id]
        hit = point_cell(patch, position[0], position[1])
        if hit is None:
            fail(f"{path}.position_q", "route node XY lies outside its patch")
        cell, row, column, local_x, local_y = hit
        subindices = point_subindices(cell[2], local_x, local_y)
        render_mask = patch_render_mask(patch, row, column)
        if not any(render_mask & (1 << subindex) for subindex in subindices):
            fail(f"{path}.position_q", "route node is not on visible support")
        type_record = types[cell[1]]
        unsafe = TYPE_LETHAL_ACID | TYPE_FALL_RESET | TYPE_WALL_COLUMN
        if not subindices or not type_record.flags & TYPE_TOP_COLLISION or type_record.flags & unsafe:
            fail(f"{path}.position_q", "route node is not on a safe collidable top")
        region_id = expect_int(item["region_id"], f"{path}.region_id", 0, 0xFFFE)
        if region_id != cell[0]:
            fail(f"{path}.region_id", "does not match the supporting cell region")
        heights = {
            point_height(patch, row, column, local_x, local_y, subindex)
            for subindex in subindices
        }
        if Fraction(position[2]) not in heights:
            fail(f"{path}.position_q", "Z does not lie on the exact triangle plane")
        if flags & ROUTE_GOAL and not type_record.flags & TYPE_GOAL:
            fail(path, "ROUTE_GOAL must lie on a goal type")
        route.append(
            RouteRecord(
                flags=flags,
                patch_id=patch_id,
                position_q=(position[0], position[1], position[2]),
                radius_q=expect_int(item["radius_q"], f"{path}.radius_q", 1, 0xFFFF),
                region_id=region_id,
            )
        )
    if len(route) < 2:
        fail("$.route", "at least start and goal route nodes are required")
    if sum(bool(node.flags & ROUTE_START) for node in route) != 1 or not route[0].flags & ROUTE_START:
        fail("$.route", "exactly the first node must carry ROUTE_START")
    if sum(bool(node.flags & ROUTE_GOAL) for node in route) != 1 or not route[-1].flags & ROUTE_GOAL:
        fail("$.route", "exactly the last node must carry ROUTE_GOAL")
    return route


def validate_goal(types: list[TypeRecord], patches: list[PatchRecord]) -> None:
    goal_types = {record.id for record in types if record.flags & TYPE_GOAL}
    if not goal_types:
        fail("$.types", "at least one goal type is required")
    if not any(
        cell[1] in goal_types and patch_render_mask(patch, row_index, column)
        for patch in patches
        for row_index, row in enumerate(patch.cell_rows)
        for column, cell in enumerate(row)
    ):
        fail("$.patches", "at least one enabled cell must use a goal type")


def all_region_ids(course: Course) -> Iterable[int]:
    for patch in course.patches:
        for row in patch.cell_rows:
            for cell in row:
                yield cell[0]
    for wall in course.walls:
        yield wall.region_id
    for anchor in course.anchors:
        yield anchor.region_id
    for node in course.route:
        yield node.region_id


def parse_course(source: dict[str, Any]) -> Course:
    root = expect_keys(source, TOP_LEVEL_KEYS, "$")
    if expect_ascii(root["format"], "$.format") != FORMAT_NAME:
        fail("$.format", f"expected {FORMAT_NAME!r}")
    if expect_int(root["schema_major"], "$.schema_major") != SCHEMA_MAJOR:
        fail("$.schema_major", f"unsupported major version; expected {SCHEMA_MAJOR}")
    schema_minor = expect_int(root["schema_minor"], "$.schema_minor")
    if schema_minor not in (SCHEMA_MINOR, SCHEMA_MINOR_EXTENDED):
        fail("$.schema_minor", "supported v1 minor versions are 0 and 1")
    if expect_int(root["q_shift"], "$.q_shift") != Q_SHIFT:
        fail("$.q_shift", f"v1 requires Q shift {Q_SHIFT}")
    bounds = int_vector(root["bounds_q"], 6, "$.bounds_q", -MAX_ABS_COORD_Q, MAX_ABS_COORD_Q)
    if bounds[0] >= bounds[3] or bounds[1] >= bounds[4] or bounds[2] >= bounds[5]:
        fail("$.bounds_q", "minimum bounds must be strictly below maximum bounds")
    feature_flags = expect_int(root["feature_flags"], "$.feature_flags", 0, 0xFFFFFFFF)
    if feature_flags & ~KNOWN_FEATURES:
        fail("$.feature_flags", "contains unknown required v1 feature bits")
    types = parse_types(root["types"])
    patches = parse_patches(root["patches"], bounds, types)
    validate_patch_overlaps(patches, types)
    patch_by_id = {patch.id: patch for patch in patches}
    walls = parse_walls(
        root["walls"], patch_by_id, types, bounds,
        (feature_flags & FEATURE_WALL_COLLISION_BOXES) != 0,
    )
    anchors = parse_anchors(root["anchors"], patch_by_id, bounds)
    route = parse_route(root["route"], patch_by_id, types, bounds)
    validate_goal(types, patches)
    required = 0
    if any(patch.layer != 0 for patch in patches):
        required |= FEATURE_LAYERED_PATCHES
    if walls:
        required |= FEATURE_EXPLICIT_WALLS
    if any(wall.collision_box_q is not None for wall in walls):
        required |= FEATURE_WALL_COLLISION_BOXES
    if any(patch.flags & PATCH_SOLID_UNDERSIDE for patch in patches):
        required |= FEATURE_SOLID_UNDERSIDE
    if any(patch.flags & PATCH_CELL_CORNERS for patch in patches):
        required |= FEATURE_CELL_CORNERS
    if any(patch.flags & PATCH_CELL_CORNERS_I32 for patch in patches):
        required |= FEATURE_CELL_CORNERS_I32 | FEATURE_ZERO_SENTINEL
    if any(patch.render_triangle_rows is not None for patch in patches):
        required |= FEATURE_RENDER_MASKS
    required |= feature_flags & FEATURE_TERRAIN_RISERS
    required |= feature_flags & FEATURE_ARCADE_TERRAIN_STEPS
    if feature_flags & FEATURE_ARCADE_TERRAIN_STEPS:
        if feature_flags & FEATURE_TERRAIN_RISERS:
            fail("$.feature_flags", "arcade terrain steps replace terrain risers")
        only = patches[0] if len(patches) == 1 else None
        if (
            only is None
            or only.cell_size_q != 64
            or only.x0 != 0
            or only.y0 != 0
            or not only.flags & PATCH_CELL_CORNERS_I32
            or only.zero_sentinel_delta_q is None
        ):
            fail(
                "$.feature_flags",
                "arcade terrain steps need one origin patch of 64 Q int32 "
                "corner cells with a zero sentinel",
            )
    if feature_flags != required:
        fail("$.feature_flags", f"must be the exact required feature mask {required}")
    if (schema_minor == SCHEMA_MINOR) != (
        (required & (FEATURE_CELL_CORNERS_I32 | FEATURE_RENDER_MASKS |
                     FEATURE_ZERO_SENTINEL | FEATURE_TERRAIN_RISERS |
                     FEATURE_WALL_COLLISION_BOXES |
                     FEATURE_ARCADE_TERRAIN_STEPS)) == 0
    ):
        fail("$.schema_minor", "v1.1 is required exactly when extended features are used")
    name = expect_ascii(root["name"], "$.name")
    if len(name) > 127:
        fail("$.name", "must contain at most 127 ASCII bytes")
    course = Course(
        anchors=anchors,
        bounds_q=(bounds[0], bounds[1], bounds[2], bounds[3], bounds[4], bounds[5]),
        course_id=expect_int(root["course_id"], "$.course_id", 1, 6),
        feature_flags=feature_flags,
        name=name,
        patches=patches,
        region_count=1,
        route=route,
        symbol=expect_ascii(root["symbol"], "$.symbol", identifier=True),
        types=types,
        walls=walls,
        schema_minor=schema_minor,
    )
    course.region_count = max(all_region_ids(course), default=0) + 1
    if course.region_count > 0xFFFF:
        fail("$", "derived region_count exceeds uint16")
    course.content_hash = native_content_hash(course)
    if course.content_hash == 0:
        fail("$", "semantic content hash may not be zero")
    return course


FNV_OFFSET = 14695981039346656037
FNV_PRIME = 1099511628211
U64_MASK = (1 << 64) - 1


def hash_byte(value: int, byte: int) -> int:
    return ((value ^ (byte & 0xFF)) * FNV_PRIME) & U64_MASK


def hash_unsigned(value: int, item: int, byte_count: int) -> int:
    for shift in range(0, byte_count * 8, 8):
        value = hash_byte(value, item >> shift)
    return value


def native_content_hash(course: Course) -> int:
    value = FNV_OFFSET
    for item, width in (
        (COURSE_MAGIC, 4),
        (SCHEMA_MAJOR, 2),
        (course.schema_minor, 2),
        (Q_SHIFT, 2),
        (course.region_count, 2),
        (course.feature_flags, 4),
        (course.course_id, 4),
        (len(course.name), 8),
    ):
        value = hash_unsigned(value, item, width)
    for byte in course.name.encode("ascii"):
        value = hash_byte(value, byte)
    for item, width in (
        *((coordinate & 0xFFFFFFFF, 4) for coordinate in course.bounds_q),
        (len(course.types), 8),
        (len(course.patches), 8),
        (sum((p.columns + 1) * (p.rows + 1) for p in course.patches), 8),
        (sum(p.columns * p.rows for p in course.patches), 8),
        (len(course.walls), 8),
        (len(course.anchors), 8),
        (len(course.route), 8),
    ):
        value = hash_unsigned(value, item, width)
    if course.feature_flags & FEATURE_CELL_CORNERS:
        value = hash_unsigned(
            value,
            sum(
                patch.columns * patch.rows * 4
                for patch in course.patches
                if patch.cell_height_rows_q is not None
            ),
            8,
        )
    if course.feature_flags & FEATURE_CELL_CORNERS_I32:
        value = hash_unsigned(
            value,
            sum(
                patch.columns * patch.rows * 4
                for patch in course.patches
                if patch.cell_height_rows_q32 is not None
            ),
            8,
        )
    if course.feature_flags & FEATURE_RENDER_MASKS:
        value = hash_unsigned(value, sum(
            patch.columns * patch.rows for patch in course.patches
        ), 8)
    if course.feature_flags & FEATURE_ZERO_SENTINEL:
        value = hash_unsigned(value, len(course.patches), 8)
    if course.feature_flags & FEATURE_WALL_COLLISION_BOXES:
        value = hash_unsigned(value, len(course.walls), 8)
    for record in course.types:
        for item, width in (
            (record.id, 2),
            (record.material_id, 2),
            (record.render_style_id, 2),
            (record.wall_height_q & 0xFFFF, 2),
            (record.flags, 4),
        ):
            value = hash_unsigned(value, item, width)
    for patch in course.patches:
        for item, width in (
            (patch.id, 4),
            (patch.layer & 0xFFFF, 2),
            (patch.columns, 2),
            (patch.rows, 2),
            (patch.cell_size_q, 2),
            (patch.deck_thickness_q, 2),
            (patch.style_id, 2),
            (patch.flags, 2),
            (patch.origin_q[0] & 0xFFFFFFFF, 4),
            (patch.origin_q[1] & 0xFFFFFFFF, 4),
            (patch.origin_q[2] & 0xFFFFFFFF, 4),
            (patch.height_offset, 4),
            ((patch.columns + 1) * (patch.rows + 1), 4),
        ):
            value = hash_unsigned(value, item, width)
        if course.feature_flags & (FEATURE_CELL_CORNERS | FEATURE_CELL_CORNERS_I32):
            for item, width in (
                (patch.corner_height_offset, 4),
                (patch.columns * patch.rows * 4
                 if (patch.cell_height_rows_q is not None or
                     patch.cell_height_rows_q32 is not None) else 0, 4),
            ):
                value = hash_unsigned(value, item, width)
        for item, width in (
            (patch.cell_offset, 4),
            (patch.columns * patch.rows, 4),
        ):
            value = hash_unsigned(value, item, width)
    for patch in course.patches:
        for row in patch.height_rows_q:
            for height in row:
                value = hash_unsigned(value, height & 0xFFFF, 2)
    if course.feature_flags & FEATURE_CELL_CORNERS:
        for patch in course.patches:
            if patch.cell_height_rows_q is None:
                continue
            for row in patch.cell_height_rows_q:
                for corners in row:
                    for height in corners:
                        value = hash_unsigned(value, height & 0xFFFF, 2)
    if course.feature_flags & FEATURE_CELL_CORNERS_I32:
        for patch in course.patches:
            if patch.cell_height_rows_q32 is None:
                continue
            for row in patch.cell_height_rows_q32:
                for corners in row:
                    for height in corners:
                        value = hash_unsigned(value, height & 0xFFFFFFFF, 4)
    for patch in course.patches:
        for row in patch.cell_rows:
            for region_id, type_id, topology, flags in row:
                for item, width in (
                    (region_id, 2),
                    (type_id, 2),
                    (flags, 2),
                    (topology & 3, 1),
                    (1 if topology & TOPO_DIAGONAL_1 else 0, 1),
                ):
                    value = hash_unsigned(value, item, width)
    if course.feature_flags & FEATURE_RENDER_MASKS:
        for patch in course.patches:
            for row_index, row in enumerate(patch.cell_rows):
                for column, cell in enumerate(row):
                    render_mask = (
                        patch.render_triangle_rows[row_index][column]
                        if patch.render_triangle_rows is not None
                        else cell[2] & 3
                    )
                    value = hash_unsigned(value, render_mask, 1)
    if course.feature_flags & FEATURE_ZERO_SENTINEL:
        for patch in course.patches:
            value = hash_unsigned(
                value,
                (patch.zero_sentinel_delta_q or 0) & 0xFFFFFFFF,
                4,
            )
            value = hash_unsigned(
                value, 1 if patch.zero_sentinel_delta_q is not None else 0, 2
            )
    for wall in course.walls:
        for item, width in (
            (wall.id, 4),
            (wall.patch_id, 4),
            (wall.type_id, 2),
            (wall.region_id, 2),
            (wall.flags, 2),
            (wall.winding, 1),
            (wall.p0_q[0] & 0xFFFFFFFF, 4),
            (wall.p0_q[1] & 0xFFFFFFFF, 4),
            (wall.p1_q[0] & 0xFFFFFFFF, 4),
            (wall.p1_q[1] & 0xFFFFFFFF, 4),
            (wall.bottom_q[0] & 0xFFFFFFFF, 4),
            (wall.bottom_q[1] & 0xFFFFFFFF, 4),
            (wall.top_q[0] & 0xFFFFFFFF, 4),
            (wall.top_q[1] & 0xFFFFFFFF, 4),
        ):
            value = hash_unsigned(value, item, width)
    if course.feature_flags & FEATURE_WALL_COLLISION_BOXES:
        for wall in course.walls:
            assert wall.collision_box_q is not None
            for coordinate in wall.collision_box_q:
                value = hash_unsigned(value, coordinate & 0xFFFFFFFF, 4)
    for anchor in course.anchors:
        fields = (
            (anchor.id, 4),
            (anchor.patch_id, 4),
            (anchor.source_type, 2),
            (anchor.kind, 2),
            (anchor.region_id, 2),
            (anchor.yaw_turn_q, 2),
            (anchor.flags, 2),
            (anchor.position_q[0] & 0xFFFFFFFF, 4),
            (anchor.position_q[1] & 0xFFFFFFFF, 4),
            (anchor.position_q[2] & 0xFFFFFFFF, 4),
            *((parameter & 0xFFFFFFFF, 4) for parameter in anchor.params),
        )
        for item, width in fields:
            value = hash_unsigned(value, item, width)
    for node in course.route:
        for item, width in (
            (node.patch_id, 4),
            (node.region_id, 2),
            (node.radius_q, 2),
            (node.flags, 2),
            (node.position_q[0] & 0xFFFFFFFF, 4),
            (node.position_q[1] & 0xFFFFFFFF, 4),
            (node.position_q[2] & 0xFFFFFFFF, 4),
        ):
            value = hash_unsigned(value, item, width)
    return value


def format_int_rows(values: Iterable[int], per_line: int = 12) -> list[str]:
    items = [str(value) for value in values]
    return [
        "    " + ", ".join(items[index : index + per_line]) + ","
        for index in range(0, len(items), per_line)
    ]


def generated_header(course: Course) -> str:
    guard = f"MARBLE_GENERATED_NATIVE_COURSE_{course.symbol.upper()}_H"
    symbol = f"native_course_{course.symbol}"
    return f"""/* Generated by tools/compile_courses.py; do not edit. */
#ifndef {guard}
#define {guard}

#include "native_course.h"

extern const NativeCourseAsset {symbol};

#endif
"""


def pointer_or_null(name: str, count: int) -> str:
    return name if count else "NULL"


def generated_source(course: Course, header_name: str) -> str:
    prefix = f"native_course_{course.symbol}"
    heights = [v for patch in course.patches for row in patch.height_rows_q for v in row]
    corner_heights = [
        value
        for patch in course.patches
        if patch.cell_height_rows_q is not None
        for row in patch.cell_height_rows_q
        for corners in row
        for value in corners
    ]
    corner_heights_i32 = [
        value
        for patch in course.patches
        if patch.cell_height_rows_q32 is not None
        for row in patch.cell_height_rows_q32
        for corners in row
        for value in corners
    ]
    render_masks = [
        (patch.render_triangle_rows[row_index][column]
         if patch.render_triangle_rows is not None else cell[2] & 3)
        for patch in course.patches
        for row_index, row in enumerate(patch.cell_rows)
        for column, cell in enumerate(row)
    ] if course.feature_flags & FEATURE_RENDER_MASKS else []
    cells = [v for patch in course.patches for row in patch.cell_rows for v in row]
    lines = [
        "/* Generated by tools/compile_courses.py; do not edit. */",
        f'#include "{header_name}"',
        "",
        "#include <stddef.h>",
        "",
        f"static const NativeCourseType {prefix}_types[] = {{",
    ]
    for record in course.types:
        lines.append(
            "    {"
            f".id = {record.id}, .material_id = {record.material_id}, "
            f".render_style_id = {record.render_style_id}, .wall_height_q = {record.wall_height_q}, "
            f".flags = {record.flags}u"
            "},"
        )
    lines.extend(("};", "", f"static const int16_t {prefix}_heights[] = {{"))
    lines.extend(format_int_rows(heights))
    lines.extend(("};", ""))
    if corner_heights:
        lines.append(f"static const int16_t {prefix}_cell_corner_heights[] = {{")
        lines.extend(format_int_rows(corner_heights))
        lines.extend(("};", ""))
    if corner_heights_i32:
        lines.append(f"static const int32_t {prefix}_cell_corner_heights_i32[] = {{")
        lines.extend(format_int_rows(corner_heights_i32))
        lines.extend(("};", ""))
    if render_masks:
        lines.append(f"static const uint8_t {prefix}_render_triangle_masks[] = {{")
        lines.extend(format_int_rows(render_masks))
        lines.extend(("};", ""))
    lines.append(f"static const NativeCourseCell {prefix}_cells[] = {{")
    for region_id, type_id, topology, flags in cells:
        lines.append(
            "    {"
            f".region_id = {region_id}, .type_id = {type_id}, .flags = {flags}, "
            f".triangle_mask = {topology & 3}, .diagonal = {1 if topology & TOPO_DIAGONAL_1 else 0}"
            "},"
        )
    lines.extend(("};", "", f"static const NativeCoursePatch {prefix}_patches[] = {{"))
    for patch in course.patches:
        lines.extend(
            (
                "    {",
                f"        .id = {patch.id}u, .layer = {patch.layer},",
                f"        .columns = {patch.columns}, .rows = {patch.rows}, .cell_size_q = {patch.cell_size_q},",
                f"        .deck_thickness_q = {patch.deck_thickness_q}, .style_id = {patch.style_id}, .flags = {patch.flags},",
                f"        .origin_x_q = {patch.origin_q[0]}, .origin_y_q = {patch.origin_q[1]}, .origin_z_q = {patch.origin_q[2]},",
                f"        .height_offset = {patch.height_offset}u, .height_count = {(patch.columns + 1) * (patch.rows + 1)}u,",
                f"        .corner_height_offset = {patch.corner_height_offset}u, .corner_height_count = {patch.columns * patch.rows * 4 if (patch.cell_height_rows_q is not None or patch.cell_height_rows_q32 is not None) else 0}u,",
                f"        .cell_offset = {patch.cell_offset}u, .cell_count = {patch.columns * patch.rows}u,",
                "    },",
            )
        )
    lines.extend(("};", ""))
    if course.feature_flags & FEATURE_ZERO_SENTINEL:
        lines.append(f"static const NativeCoursePatchExtension {prefix}_patch_extensions[] = {{")
        for patch in course.patches:
            sentinel = patch.zero_sentinel_delta_q or 0
            flags = 1 if patch.zero_sentinel_delta_q is not None else 0
            lines.append(
                "    {"
                f".zero_sentinel_delta_q = {sentinel}, .flags = {flags}, .reserved = 0"
                "},"
            )
        lines.extend(("};", ""))
    if course.feature_flags & FEATURE_WALL_COLLISION_BOXES:
        lines.append(
            f"static const NativeCourseWallCollisionBox "
            f"{prefix}_wall_collision_boxes[] = {{"
        )
        for wall in course.walls:
            assert wall.collision_box_q is not None
            min_x, min_y, max_x, max_y = wall.collision_box_q
            lines.append(
                "    {"
                f".min_x_q = {min_x}, .min_y_q = {min_y}, "
                f".max_x_q = {max_x}, .max_y_q = {max_y}"
                "},"
            )
        lines.extend(("};", ""))
    if course.schema_minor == SCHEMA_MINOR_EXTENDED:
        lines.extend((
            f"static const NativeCourseExtension {prefix}_extension = {{",
            "    .byte_size = sizeof(NativeCourseExtension), .reserved = 0,",
            f"    .cell_corner_deltas_q32 = {pointer_or_null(prefix + '_cell_corner_heights_i32', len(corner_heights_i32))}, .cell_corner_delta_q32_count = {len(corner_heights_i32)}u,",
            f"    .render_triangle_masks = {pointer_or_null(prefix + '_render_triangle_masks', len(render_masks))}, .render_triangle_mask_count = {len(render_masks)}u,",
            f"    .patch_extensions = {pointer_or_null(prefix + '_patch_extensions', len(course.patches) if course.feature_flags & FEATURE_ZERO_SENTINEL else 0)}, .patch_extension_count = {len(course.patches) if course.feature_flags & FEATURE_ZERO_SENTINEL else 0}u,",
            f"    .wall_collision_boxes = {pointer_or_null(prefix + '_wall_collision_boxes', len(course.walls) if course.feature_flags & FEATURE_WALL_COLLISION_BOXES else 0)}, .wall_collision_box_count = {len(course.walls) if course.feature_flags & FEATURE_WALL_COLLISION_BOXES else 0}u,",
            "};",
            "",
        ))
    if course.walls:
        lines.append(f"static const NativeCourseWall {prefix}_walls[] = {{")
        for wall in course.walls:
            lines.extend(
                (
                    "    {",
                    f"        .id = {wall.id}u, .patch_id = {wall.patch_id}u, .type_id = {wall.type_id}, .region_id = {wall.region_id},",
                    f"        .flags = {wall.flags}, .winding = {wall.winding}, .reserved = 0,",
                    f"        .x0_q = {wall.p0_q[0]}, .y0_q = {wall.p0_q[1]}, .x1_q = {wall.p1_q[0]}, .y1_q = {wall.p1_q[1]},",
                    f"        .bottom0_q = {wall.bottom_q[0]}, .bottom1_q = {wall.bottom_q[1]},",
                    f"        .top0_q = {wall.top_q[0]}, .top1_q = {wall.top_q[1]},",
                    "    },",
                )
            )
        lines.extend(("};", ""))
    if course.anchors:
        lines.append(f"static const NativeCourseAnchor {prefix}_anchors[] = {{")
        for anchor in course.anchors:
            lines.extend(
                (
                    "    {",
                    f"        .id = {anchor.id}u, .patch_id = {anchor.patch_id}u, .source_type = {anchor.source_type},",
                    f"        .kind = {anchor.kind}, .region_id = {anchor.region_id}, .yaw_turn_q = {anchor.yaw_turn_q},",
                    f"        .flags = {anchor.flags}, .reserved = 0,",
                    f"        .x_q = {anchor.position_q[0]}, .y_q = {anchor.position_q[1]}, .z_q = {anchor.position_q[2]},",
                    "        .parameters = {" + ", ".join(str(v) for v in anchor.params) + "},",
                    "    },",
                )
            )
        lines.extend(("};", ""))
    if course.route:
        lines.append(f"static const NativeCourseRouteNode {prefix}_route[] = {{")
        for node in course.route:
            lines.extend(
                (
                    "    {",
                    f"        .patch_id = {node.patch_id}u, .region_id = {node.region_id}, .radius_q = {node.radius_q},",
                    f"        .flags = {node.flags}, .reserved = 0,",
                    f"        .x_q = {node.position_q[0]}, .y_q = {node.position_q[1]}, .z_q = {node.position_q[2]},",
                    "    },",
                )
            )
        lines.extend(("};", ""))
    lines.extend(
        (
            f"const NativeCourseAsset {prefix} = {{",
            "    .magic = NATIVE_COURSE_MAGIC,",
            f"    .version_major = {SCHEMA_MAJOR}, .version_minor = {course.schema_minor}, .q_shift = {Q_SHIFT},",
            f"    .region_count = {course.region_count}, .required_features = {course.feature_flags}u,",
            f"    .course_id = {course.course_id}u,",
            f"    .content_hash = UINT64_C({course.content_hash}),",
            f"    .name = {json.dumps(course.name)}, .name_length = {len(course.name)}u,",
            f"    .bounds_min_x_q = {course.bounds_q[0]}, .bounds_min_y_q = {course.bounds_q[1]}, .bounds_min_z_q = {course.bounds_q[2]},",
            f"    .bounds_max_x_q = {course.bounds_q[3]}, .bounds_max_y_q = {course.bounds_q[4]}, .bounds_max_z_q = {course.bounds_q[5]},",
            f"    .types = {prefix}_types, .type_count = {len(course.types)}u,",
            f"    .patches = {prefix}_patches, .patch_count = {len(course.patches)}u,",
            f"    .height_deltas_q = {prefix}_heights, .height_delta_count = {len(heights)}u,",
            f"    .cell_corner_deltas_q = {pointer_or_null(prefix + '_cell_corner_heights', len(corner_heights))}, .cell_corner_delta_count = {len(corner_heights)}u,",
            f"    .cells = {prefix}_cells, .cell_count = {len(cells)}u,",
            f"    .walls = {pointer_or_null(prefix + '_walls', len(course.walls))}, .wall_count = {len(course.walls)}u,",
            f"    .anchors = {pointer_or_null(prefix + '_anchors', len(course.anchors))}, .anchor_count = {len(course.anchors)}u,",
            f"    .route = {prefix}_route, .route_count = {len(course.route)}u,",
            *( (f"    .extension = &{prefix}_extension,",)
               if course.schema_minor == SCHEMA_MINOR_EXTENDED else () ),
            "};",
            "",
        )
    )
    return "\n".join(lines)


def write_if_changed(path: Path, text: str) -> None:
    encoded = text.encode("utf-8")
    try:
        old = path.read_bytes()
    except FileNotFoundError:
        old = None
    if old == encoded:
        return
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_suffix(path.suffix + ".tmp")
    temporary.write_bytes(encoded)
    temporary.replace(path)


def compile_course(
    input_path: Path, output_directory: Path, check: bool
) -> tuple[Path, Path, Course]:
    course = parse_course(load_canonical_json(input_path))
    base = f"native_course_{course.symbol}"
    header_path = output_directory / f"{base}.h"
    source_path = output_directory / f"{base}.c"
    outputs = (
        (header_path, generated_header(course)),
        (source_path, generated_source(course, header_path.name)),
    )
    if check:
        stale: list[str] = []
        for path, expected in outputs:
            try:
                actual = path.read_text(encoding="utf-8")
            except FileNotFoundError:
                stale.append(str(path))
            else:
                if actual != expected:
                    stale.append(str(path))
        if stale:
            raise CourseError("generated output is missing or stale: " + ", ".join(stale))
    else:
        for path, text in outputs:
            write_if_changed(path, text)
    return source_path, header_path, course


def argument_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="validate marble-course JSON v1 and emit deterministic C"
    )
    parser.add_argument("input", type=Path, help="canonical .course.json input")
    parser.add_argument(
        "--out-dir",
        type=Path,
        default=Path("build/generated"),
        help="generated output directory (default: build/generated)",
    )
    parser.add_argument(
        "--check", action="store_true", help="fail if generated files are missing or stale"
    )
    return parser


def main(argv: Sequence[str] | None = None) -> int:
    args = argument_parser().parse_args(argv)
    try:
        source_path, header_path, course = compile_course(args.input, args.out_dir, args.check)
    except CourseError as error:
        print(f"course compiler: error: {error}", file=sys.stderr)
        return 1
    action = "checked" if args.check else "generated"
    print(
        f"{action} {source_path} {header_path} "
        f"content_hash={course.content_hash:016x}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
