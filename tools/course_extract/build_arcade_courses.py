#!/usr/bin/env python3
"""Build all 6 ROM-free production Arcade Marble Madness course JSONs.

Run once against the local assembled 68010 image to emit tracked JSONs into
data/courses/arcade/.  At build and runtime, Makefile compiles only the
tracked JSONs with zero ROM dependency.
"""

from __future__ import annotations

import argparse
import heapq
import importlib.util
import json
import sys
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parents[2]
DECODER_PATH = ROOT / "tools" / "course_extract" / "arcade_terrain.py"
DYNAMIC_PATH = ROOT / "tools" / "course_extract" / "extract_dynamic_owners.py"
PREVIEW_PATH = ROOT / "tools" / "course_extract" / "build_arcade_preview_courses.py"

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
BASE_FEATURES = (
    FEATURE_CELL_CORNERS_I32
    | FEATURE_RENDER_MASKS
    | FEATURE_ZERO_SENTINEL
    | FEATURE_TERRAIN_RISERS
)

# Arcade quad corners are (P00, P10, P11, P01); native_course corners are (00, 10, 01, 11).
REVIEW_TO_NATIVE_CORNER = (0, 1, 3, 2)
ARCADE_TO_NATIVE_LANE = (1, 0, 3, 2)  # P00=1, P10=0, P11=3, P01=2

LEVEL_CONFIGS = [
    {
        "index": 0,
        "slug": "practice",
        "course_id": 1,
        "columns": 101,
        "rows": 101,
        "start_cell": (17, 17),
        "goal_cell": (75, 65),
        "goal_radius_q": 218,
        "init_seq_addr": 0x16658,
    },
    {
        "index": 1,
        "slug": "beginner",
        "course_id": 2,
        "columns": 129,
        "rows": 129,
        "start_cell": (27, 13),
        "goal_cell": (111, 109),
        "goal_radius_q": 115,
        "init_seq_addr": 0x21156,
    },
    {
        "index": 2,
        "slug": "intermediate",
        "course_id": 3,
        "columns": 117,
        "rows": 117,
        "start_cell": (22, 9),
        "goal_cell": (93, 101),
        "goal_radius_q": 128,
        "init_seq_addr": None,
    },
    {
        "index": 3,
        "slug": "aerial",
        "course_id": 4,
        "columns": 129,
        "rows": 129,
        "start_cell": (10, 23),
        "goal_cell": (114, 104),
        "goal_radius_q": 128,
        "init_seq_addr": None,
    },
    {
        "index": 4,
        "slug": "silly",
        "course_id": 5,
        "columns": 140,
        "rows": 140,
        "start_cell": (125, 124),
        "goal_cell": (20, 18),
        "goal_radius_q": 128,
        "init_seq_addr": None,
    },
    {
        "index": 5,
        "slug": "ultimate",
        "course_id": 6,
        "columns": 121,
        "rows": 121,
        "start_cell": (11, 16),
        "goal_cell": (88, 89),
        "goal_radius_q": 128,
        "init_seq_addr": 0x24E2A,
    },
]


def load_module(name: str, path: Path) -> Any:
    spec = importlib.util.spec_from_file_location(name, path)
    assert spec is not None and spec.loader is not None
    mod = importlib.util.module_from_spec(spec)
    sys.modules[name] = mod
    spec.loader.exec_module(mod)
    return mod


def canonical_bytes(value: object) -> bytes:
    return (
        json.dumps(value, ensure_ascii=True, separators=(",", ":"), sort_keys=True)
        + "\n"
    ).encode("ascii")


def raw_to_delta_q(raw_height: int | None) -> int:
    if raw_height is None or raw_height == 0:
        return ZERO_SENTINEL_Q
    if raw_height >= 0x8000:
        raw_height -= 0x10000
    return (raw_height - 0x4000) * 8


def cell_point_z_q(corners_q: list[int], local_x: int, local_y: int) -> int | None:
    # topology 3 uses diagonal local_y == local_x:
    # subindex 0 (local_y <= local_x): (0,0)->c[0], (64,0)->c[1], (64,64)->c[3]
    # subindex 1 (local_y >= local_x): (0,0)->c[0], (0,64)->c[2], (64,64)->c[3]
    if local_y <= local_x:
        num = (corners_q[1] - corners_q[0]) * local_x + (corners_q[3] - corners_q[1]) * local_y
    else:
        num = (corners_q[2] - corners_q[0]) * local_y + (corners_q[3] - corners_q[2]) * local_x
    if num % CELL_SIZE_Q != 0:
        return None
    return corners_q[0] + num // CELL_SIZE_Q


# Shared-corner step checks in Arcade P00/P10/P11/P01 indexing:
# quad indices are (NW=0, NE=1, SE=2, SW=3)
ARCADE_SHARED_EDGES = {
    (1, 0): ((1, 2), (0, 3)),
    (-1, 0): ((0, 3), (1, 2)),
    (0, 1): ((3, 2), (0, 1)),
    (0, -1): ((0, 1), (3, 2)),
}


def _quad_ok(quad: tuple[int | None, ...] | None) -> bool:
    return quad is not None and all(v is not None and v > 0 for v in quad)


def _cardinal_step_ok(
    by_coord: dict[tuple[int, int], tuple[int | None, ...]],
    u: tuple[int, int],
    da: int,
    db: int,
) -> bool:
    v = (u[0] + da, u[1] + db)
    qu = by_coord.get(u)
    qv = by_coord.get(v)
    if not _quad_ok(qu) or not _quad_ok(qv):
        return False
    u_idx, v_idx = ARCADE_SHARED_EDGES[(da, db)]
    assert qu is not None and qv is not None
    return (qv[v_idx[0]] - qu[u_idx[0]] <= 0) and (qv[v_idx[1]] - qu[u_idx[1]] <= 0)  # type: ignore[operator]


def _cardinal_step_gap(
    state_coords: list[dict[tuple[int, int], tuple[int | None, ...]]],
    u: tuple[int, int],
    da: int,
    db: int,
    min_avg_raw: float | None = None,
) -> float | None:
    v = (u[0] + da, u[1] + db)
    u_idx, v_idx = ARCADE_SHARED_EDGES[(da, db)]
    best_gap: float | None = None
    for by_coord in state_coords:
        qu = by_coord.get(u)
        qv = by_coord.get(v)
        if not _quad_ok(qu) or not _quad_ok(qv):
            continue
        if min_avg_raw is not None and (
            _avg_raw(qu) < min_avg_raw or _avg_raw(qv) < min_avg_raw
        ):
            continue
        assert qu is not None and qv is not None
        d0 = qv[v_idx[0]] - qu[u_idx[0]]  # type: ignore[operator]
        d1 = qv[v_idx[1]] - qu[u_idx[1]]  # type: ignore[operator]
        if d0 <= 0 and d1 <= 0:
            gap = float(max(-d0, -d1))
            if best_gap is None or gap < best_gap:
                best_gap = gap
    return best_gap


def _cardinal_step_ok_any(
    state_coords: list[dict[tuple[int, int], tuple[int | None, ...]]],
    u: tuple[int, int],
    da: int,
    db: int,
    min_avg_raw: float | None = None,
) -> bool:
    return _cardinal_step_gap(state_coords, u, da, db, min_avg_raw) is not None


def _avg_raw(quad: tuple[int | None, ...] | None) -> float:
    vals = [float(v) for v in (quad or ()) if v is not None and v > 0]
    return sum(vals) / len(vals) if vals else 0.0


def _cell_hazard(
    coords_list: list[dict[tuple[int, int], tuple[int | None, ...]]],
    cell: tuple[int, int],
    min_avg_raw: float | None = None,
) -> bool:
    return not any(
        _quad_ok(sc.get(cell))
        and (min_avg_raw is None or _avg_raw(sc.get(cell)) >= min_avg_raw)
        for sc in coords_list
    )


def compute_route_cells(
    by_coord: dict[tuple[int, int], tuple[int | None, ...]],
    start: tuple[int, int],
    goal: tuple[int, int],
    allow_uphill_catapult: bool = False,
    state_coords: list[dict[tuple[int, int], tuple[int | None, ...]]] | None = None,
    min_avg_raw: float | None = None,
    allow_intermediate_warp: bool = False,
) -> list[tuple[int, int]]:
    coords_list = state_coords if state_coords else [by_coord]
    # Precompute center-corridor clearance penalty so routes hug centers rather than lips/voids.
    clearance_cost: dict[tuple[int, int], float] = {}
    for cell in by_coord:
        if _cell_hazard(coords_list, cell, min_avg_raw):
            continue
        penalty = 0.0
        for da in (-1, 0, 1):
            for db in (-1, 0, 1):
                if da == 0 and db == 0:
                    continue
                nb = (cell[0] + da, cell[1] + db)
                if _cell_hazard(coords_list, nb, min_avg_raw):
                    penalty = max(penalty, 10.0)
                elif all(
                    _quad_ok(sc.get(cell)) and _quad_ok(sc.get(nb))
                    and (_avg_raw(sc.get(cell)) - _avg_raw(sc.get(nb))) > 96.0
                    for sc in coords_list
                ):
                    penalty = max(penalty, 10.0)
                elif da == 0 or db == 0:
                    if not _cardinal_step_ok_any(coords_list, cell, da, db, min_avg_raw) and not _cardinal_step_ok_any(coords_list, nb, -da, -db, min_avg_raw):
                        penalty = max(penalty, 10.0)
        if penalty == 0.0:
            for da in range(-2, 3):
                for db in range(-2, 3):
                    if abs(da) <= 1 and abs(db) <= 1:
                        continue
                    nb = (cell[0] + da, cell[1] + db)
                    if _cell_hazard(coords_list, nb, min_avg_raw):
                        penalty = 2.0
                        break
                    elif all(
                        _quad_ok(sc.get(cell)) and _quad_ok(sc.get(nb))
                        and (_avg_raw(sc.get(cell)) - _avg_raw(sc.get(nb))) > 96.0
                        for sc in coords_list
                    ):
                        penalty = 2.0
                        break
                if penalty > 0.0:
                    break
        clearance_cost[cell] = penalty

    dist: dict[tuple[int, int], float] = {start: 0.0}
    prev: dict[tuple[int, int], tuple[int, int]] = {}
    pq: list[tuple[float, tuple[int, int]]] = [(0.0, start)]
    while pq:
        cost, u = heapq.heappop(pq)
        if u == goal:
            break
        if cost > dist.get(u, 1e18):
            continue
        u_z = _avg_raw(by_coord.get(u))
        neighbors: list[tuple[tuple[int, int], float]] = []
        for da, db in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            gap = _cardinal_step_gap(coords_list, u, da, db, min_avg_raw)
            if gap is not None:
                v = (u[0] + da, u[1] + db)
                vz = _avg_raw(by_coord.get(v))
                dz_up = max(0.0, vz - u_z)
                dz_dn = max(0.0, u_z - vz)
                cliff_cost = (gap / 8.0) * 12.0 if gap > 4.0 else 0.0
                dz_cost = (dz_up / 32.0) * 30.0 + (dz_dn / 32.0) * 1.0 + cliff_cost
                neighbors.append((v, 1.0 + dz_cost + clearance_cost.get(v, 0.0)))
        for da, db in ((1, 1), (1, -1), (-1, 1), (-1, -1)):
            v = (u[0] + da, u[1] + db)
            m1 = (u[0] + da, u[1])
            m2 = (u[0], u[1] + db)
            g1a = _cardinal_step_gap(coords_list, u, da, 0, min_avg_raw)
            g1b = _cardinal_step_gap(coords_list, m1, 0, db, min_avg_raw)
            g2a = _cardinal_step_gap(coords_list, u, 0, db, min_avg_raw)
            g2b = _cardinal_step_gap(coords_list, m2, da, 0, min_avg_raw)
            ok1 = g1a is not None and g1b is not None and max(g1a, g1b) <= 4.0
            ok2 = g2a is not None and g2b is not None and max(g2a, g2b) <= 4.0
            if ok1 and ok2:
                vz = _avg_raw(by_coord.get(v))
                dz_up = max(0.0, vz - u_z)
                dz_dn = max(0.0, u_z - vz)
                dz_cost = (dz_up / 32.0) * 30.0 + (dz_dn / 32.0) * 1.0
                neighbors.append((v, 1.4142 + dz_cost + clearance_cost.get(v, 0.0)))
        if allow_uphill_catapult and u == (88, 89):
            neighbors.append(((85, 85), 10.0))
        if allow_intermediate_warp and u in ((75, 73), (75, 80)):
            neighbors.append(((82, 77), 5.0))
        for v, step_cost in neighbors:
            nc = cost + step_cost
            if nc < dist.get(v, 1e18):
                dist[v] = nc
                prev[v] = u
                heapq.heappush(pq, (nc, v))
    if goal not in prev:
        raise RuntimeError(f"no route found from {start} to {goal}")
    path = []
    cur = goal
    while cur in prev:
        path.append(cur)
        cur = prev[cur]
    path.append(start)
    path.reverse()
    simp = [path[0]]
    for k in range(1, len(path) - 1):
        p0 = simp[-1]
        p1 = path[k]
        p2 = path[k + 1]
        d_prev = (p1[0] - path[k - 1][0], p1[1] - path[k - 1][1])
        d_next = (p2[0] - p1[0], p2[1] - p1[1])
        jump_before = abs(d_prev[0]) > 1 or abs(d_prev[1]) > 1
        jump_after = abs(d_next[0]) > 1 or abs(d_next[1]) > 1
        z_change = (
            abs(_avg_raw(by_coord.get(p1)) - _avg_raw(by_coord.get(path[k - 1]))) > 2.0
            or abs(_avg_raw(by_coord.get(p2)) - _avg_raw(by_coord.get(p1))) > 2.0
        )
        d2 = (p1[0] - p0[0]) ** 2 + (p1[1] - p0[1]) ** 2
        if jump_before or jump_after or z_change or d_prev != d_next or d2 >= 9:
            simp.append(p1)
    simp.append(path[-1])
    return simp


def build_course_json(
    at: Any,
    edo: Any,
    preview_mod: Any,
    img: Any,
    data: bytes,
    cfg: dict[str, Any],
) -> tuple[dict[str, Any], dict[str, Any] | None]:
    idx = cfg["index"]
    slug = cfg["slug"]
    cols = cfg["columns"]
    rows = cfg["rows"]
    lvl = at.build_level(img, idx)

    dyn_entry: dict[str, Any] | None = None
    if cfg["init_seq_addr"] is not None:
        seq = edo.render_sequence(data, cfg["init_seq_addr"])
        state_words = [rec["words"] for rec in seq["records"]]
        at.set_dynamic_words(img, lvl, state_words[0], f"init_{slug}")

        # Build corner bindings & per-state variants for dynamic runtime
        affected: list[dict[str, Any]] = []
        for a, b, _, _ in at.cell_domain(lvl):
            owners = lvl.quad_dynamic_word_indices(a, b)
            for review_corner, word_index in enumerate(owners):
                if word_index is None:
                    continue
                affected.append(
                    {
                        "a": a,
                        "b": b,
                        "cell_index": b * cols + a,
                        "corner_index": REVIEW_TO_NATIVE_CORNER[review_corner],
                        "decode_lane": review_corner,
                        "word_index": word_index,
                    }
                )
        # Collect unique raw words per binding across all states (+ Practice/Beginner startup vectors)
        extra_vectors: list[list[int]] = []
        if slug == "practice":
            # Include startup default 0 and all 6 states
            extra_vectors.append([0] * len(state_words[0]))
        elif slug == "beginner":
            # Include B0..B6 and power-on/Practice overlap startup words
            extra_vectors.append([0] * len(state_words[0]))
            extra_vectors.append([0xF040] * 9 + [0] * (len(state_words[0]) - 9))

        variants_by_binding: list[list[dict[str, int]]] = [[] for _ in affected]
        seen_raw: list[set[int]] = [set() for _ in affected]
        for words in state_words + extra_vectors:
            at.set_dynamic_words(img, lvl, words, f"resolve_{slug}")
            for bi, binfo in enumerate(affected):
                raw = words[binfo["word_index"]]
                if raw in seen_raw[bi]:
                    continue
                seen_raw[bi].add(raw)
                quad = lvl.quad(binfo["a"], binfo["b"])
                delta_q = raw_to_delta_q(quad[binfo["decode_lane"]])
                variants_by_binding[bi].append({"raw_word": raw, "delta_q": delta_q})

        # Restore initial state words
        at.set_dynamic_words(img, lvl, state_words[0], f"restore_{slug}")
        dyn_entry = {
            "slug": slug,
            "course_id": cfg["course_id"],
            "word_count": len(state_words[0]),
            "state_words": state_words,
            "bindings": affected,
            "variants_by_binding": variants_by_binding,
        }

    by_coord: dict[tuple[int, int], tuple[int, int, int, int]] = {}
    for a, b, _, _ in at.cell_domain(lvl):
        by_coord[(a, b)] = lvl.quad(a, b)
    if slug == "ultimate":
        for fa in (28, 29):
            for fb in (27, 28):
                by_coord[(fa, fb)] = (0x4000, 0x4000, 0x4000, 0x4000)

    cell_rows, corner_rows, render_rows = [], [], []
    for b in range(rows):
        cell_row, corner_row, render_row = [], [], []
        for a in range(cols):
            quad = by_coord.get((a, b))
            if quad is None:
                cell_row.append([0, 0, 0, 0])
                corner_row.append([ZERO_SENTINEL_Q] * 4)
                render_row.append(0)
                continue
            native = [ZERO_SENTINEL_Q] * 4
            for review_idx, native_idx in enumerate(REVIEW_TO_NATIVE_CORNER):
                native[native_idx] = raw_to_delta_q(quad[review_idx])
            cell_row.append([0, 1, 3, 0])
            corner_row.append(native)
            render_row.append(3)
        cell_rows.append(cell_row)
        corner_rows.append(corner_row)
        render_rows.append(render_row)

    ga, gb = cfg["goal_cell"]
    if cell_rows[gb][ga][1] != 1:
        raise ValueError(f"{slug}: goal cell {(ga, gb)} is void")
    cell_rows[gb][ga][1] = 2

    walls = []
    if slug == "practice":
        walls, _ = preview_mod._practice_walls_and_provenance()

    state_coords: list[dict[tuple[int, int], tuple[int | None, ...]]] = [by_coord]
    if slug == "ultimate" and dyn_entry is not None:
        state_coords = []
        for s_words in dyn_entry["state_words"]:
            at.set_dynamic_words(img, lvl, s_words, f"route_{slug}")
            sc = {(a, b): lvl.quad(a, b) for a, b, _, _ in at.cell_domain(lvl)}
            for fa in (28, 29):
                for fb in (27, 28):
                    sc[(fa, fb)] = (0x4000, 0x4000, 0x4000, 0x4000)
            state_coords.append(sc)
        at.set_dynamic_words(img, lvl, dyn_entry["state_words"][0], f"restore_route_{slug}")

    if slug == "practice":
        route_cells = list(preview_mod.PRACTICE_ROUTE_CELLS)
    elif slug == "beginner":
        # Aim directly into THROAT_B (86, 86) and emerge at THROAT_EXIT (83, 92).
        raw_beginner = [
            pt for section in preview_mod.BEGINNER_ROUTE_CELL_SECTIONS for pt in section
        ]
        route_cells = []
        for pt in raw_beginner:
            if pt == (85, 86):
                route_cells.append((86, 86))
            elif pt == (84, 91):
                continue
            else:
                route_cells.append(pt)
    else:
        route_cells = compute_route_cells(
            by_coord,
            cfg["start_cell"],
            cfg["goal_cell"],
            allow_uphill_catapult=(slug == "silly"),
            state_coords=state_coords,
            min_avg_raw=(0x4000 - 44.0) if slug == "ultimate" else None,
            allow_intermediate_warp=(slug == "intermediate"),
        )

    def _is_drop_or_void(a: int, b: int, ref_z: float) -> bool:
        if _cell_hazard(state_coords, (a, b)):
            return True
        return all(
            _quad_ok(sc.get((a, b))) and (ref_z - _avg_raw(sc.get((a, b)))) > 96.0
            for sc in state_coords
        )

    route = []
    for i, (ra, rb) in enumerate(route_cells):
        cx_q = ra * CELL_SIZE_Q + CELL_SIZE_Q // 2
        cy_q = rb * CELL_SIZE_Q + CELL_SIZE_Q // 2
        if slug not in ("practice", "beginner") and 0 < i < len(route_cells) - 1:
            ref_z = _avg_raw(by_coord.get((ra, rb)))
            if (
                _is_drop_or_void(ra - 1, rb, ref_z)
                and _is_drop_or_void(ra + 2, rb, ref_z)
                and not _is_drop_or_void(ra + 1, rb, ref_z)
            ):
                cx_q += 16
            elif (
                _is_drop_or_void(ra + 1, rb, ref_z)
                and _is_drop_or_void(ra - 2, rb, ref_z)
                and not _is_drop_or_void(ra - 1, rb, ref_z)
            ):
                cx_q -= 16
            if (
                _is_drop_or_void(ra, rb - 1, ref_z)
                and _is_drop_or_void(ra, rb + 2, ref_z)
                and not _is_drop_or_void(ra, rb + 1, ref_z)
            ):
                cy_q += 16
            elif (
                _is_drop_or_void(ra, rb + 1, ref_z)
                and _is_drop_or_void(ra, rb - 2, ref_z)
                and not _is_drop_or_void(ra, rb - 1, ref_z)
            ):
                cy_q -= 16
        z_q = cell_point_z_q(corner_rows[rb][ra], cx_q - ra * CELL_SIZE_Q, cy_q - rb * CELL_SIZE_Q)
        if z_q is None:
            cx_q = ra * CELL_SIZE_Q + CELL_SIZE_Q // 2
            cy_q = rb * CELL_SIZE_Q + CELL_SIZE_Q // 2
            z_q = cell_point_z_q(corner_rows[rb][ra], CELL_SIZE_Q // 2, CELL_SIZE_Q // 2)
            assert z_q is not None
        pos_q = [cx_q, cy_q, z_q]
        default_rad_q = 32 if slug in ("practice", "beginner") else 28
        rad_q = 115 if i == 0 else (cfg["goal_radius_q"] if i + 1 == len(route_cells) else default_rad_q)
        flags = (1 if i == 0 else 0) | (2 if i + 1 == len(route_cells) else 0)
        route.append(
            {
                "flags": flags,
                "patch_id": PATCH_ID,
                "position_q": pos_q,
                "radius_q": rad_q,
                "region_id": 0,
            }
        )

    patch = {
        "cell_height_rows_q32": corner_rows,
        "cell_rows": cell_rows,
        "cell_size_q": CELL_SIZE_Q,
        "columns": cols,
        "deck_thickness_q": 0,
        "flags": PATCH_CELL_CORNERS_I32,
        "height_rows_q": [[0] * (cols + 1) for _ in range(rows + 1)],
        "id": PATCH_ID,
        "layer": 0,
        "origin_q": [0, 0, 0],
        "render_triangle_rows": render_rows,
        "rows": rows,
        "style_id": 1,
        "zero_sentinel_delta_q": ZERO_SENTINEL_Q,
    }

    heights = [v for row in corner_rows for corners in row for v in corners]
    extra_z = [node["position_q"][2] for node in route]
    extra_z.extend(v for wall in walls for v in wall["bottom_q"] + wall["top_q"])
    minimum_z = min(heights + extra_z)
    maximum_z = max(heights + extra_z) + CELL_SIZE_Q

    feature_flags = BASE_FEATURES
    if walls:
        feature_flags |= FEATURE_EXPLICIT_WALLS | FEATURE_WALL_COLLISION_BOXES

    course = {
        "anchors": [],
        "bounds_q": [0, 0, minimum_z, cols * CELL_SIZE_Q, rows * CELL_SIZE_Q, maximum_z],
        "course_id": cfg["course_id"],
        "feature_flags": feature_flags,
        "format": "marble-course",
        "name": f"ARCADE {slug.upper()} RACE",
        "patches": [patch],
        "q_shift": 8,
        "route": route,
        "schema_major": 1,
        "schema_minor": 1,
        "symbol": f"arcade_{slug}",
        "types": [
            {"flags": 0, "id": 0, "material_id": 0, "name": "void", "render_style_id": 0, "wall_height_q": 0},
            {"flags": 3, "id": 1, "material_id": 0, "name": "arcade_stone", "render_style_id": 1, "wall_height_q": 0},
            {"flags": 11, "id": 2, "material_id": 0, "name": "arcade_goal", "render_style_id": 1, "wall_height_q": 0},
            {"flags": 64, "id": 3, "material_id": 3, "name": "arcade_proxy_bar", "render_style_id": 4, "wall_height_q": 0},
        ],
        "walls": walls,
    }
    return course, dyn_entry


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--image", type=Path, required=True)
    parser.add_argument("--out-dir", type=Path, default=ROOT / "data" / "courses" / "arcade")
    args = parser.parse_args()

    at = load_module("arcade_terrain_mod", DECODER_PATH)
    edo = load_module("extract_dyn_mod", DYNAMIC_PATH)
    preview_mod = load_module("preview_mod", PREVIEW_PATH)

    img = at.Image(args.image)
    data = args.image.read_bytes()
    args.out_dir.mkdir(parents=True, exist_ok=True)

    dynamic_levels = []
    for cfg in LEVEL_CONFIGS:
        course, dyn_entry = build_course_json(at, edo, preview_mod, img, data, cfg)
        out_path = args.out_dir / f"arcade_{cfg['slug']}.course.json"
        out_path.write_bytes(canonical_bytes(course))
        print(f"wrote {out_path} ({len(course['route'])} route nodes, walls={len(course['walls'])})")
        if dyn_entry is not None:
            dynamic_levels.append(dyn_entry)

    dyn_path = args.out_dir / "arcade_dynamic_programs.json"
    dyn_doc = {
        "format": "arcade-dynamic-programs-v1",
        "levels": dynamic_levels,
    }
    dyn_path.write_bytes(canonical_bytes(dyn_doc))
    print(f"wrote {dyn_path} ({len(dynamic_levels)} dynamic levels)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
