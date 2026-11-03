#!/usr/bin/env python3
"""ROM-free regression tests for the tracked arcade terrain decoder."""

from __future__ import annotations

import json
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools" / "course_extract"))
import arcade_terrain as T  # noqa: E402


def synthetic_level(rows: int) -> T.Level:
    level = T.Level(
        index=0,
        name="synthetic",
        header=T.Header(*([0] * 16)),
        loader_bank=0,
        play_bank=0,
        row_offsets=[0] * rows,
    )
    level.indices = [[0] * 0x16 for _ in range(rows)]
    level.codes = [[0] * 0x16 for _ in range(rows)]
    level.outs = [[[0, 0, 0, 0] for _ in range(0x16)] for _ in range(rows)]
    return level


def set_vertex(level: T.Level, a: int, b: int, values: list[int | None]) -> None:
    row, column = T.Level.vertex_to_rc(a, b)
    level.outs[row][column] = values


class PhysicalQuadTests(unittest.TestCase):
    def test_quad_assembles_four_adjacent_vertex_slots(self) -> None:
        level = synthetic_level(12)
        a, b = 20, 10
        set_vertex(level, a, b, [101, 11, 102, 103])
        set_vertex(level, a + 1, b, [22, 201, 202, 203])
        set_vertex(level, a + 1, b + 1, [301, 302, 303, 33])
        set_vertex(level, a, b + 1, [401, 402, 44, 403])

        self.assertEqual(level.quad(a, b), (11, 22, 33, 44))

    def test_quad_dynamic_owners_follow_the_same_adjacent_vertices(self) -> None:
        level = synthetic_level(12)
        a, b = 20, 10
        for (va, vb), word_index in zip(
            ((a, b), (a + 1, b), (a + 1, b + 1), (a, b + 1)),
            (3, 5, 7, 11),
        ):
            row, column = T.Level.vertex_to_rc(va, vb)
            level.codes[row][column] = 0x800 + 2 * word_index

        self.assertEqual(
            level.quad_dynamic_word_indices(a, b),
            (3, 5, 7, 11),
        )

    def test_full_domain_retains_all_zero_cells(self) -> None:
        level = synthetic_level(2)
        cells = list(T.quad_grid(level))

        self.assertEqual(len(cells), 22 + 21)
        self.assertTrue(all(q == (0, 0, 0, 0) for _, q, _ in cells))
        self.assertEqual(T.summarise(level)["physical_states"], {"all_zero": 43})

    def test_mixed_zero_render_mask_is_separate_from_collision(self) -> None:
        self.assertEqual(T.COLLISION_TRIANGLE_MASK, 0b11)
        self.assertEqual(T.visible_top_candidate_mask((1, 2, 3, 0)), 0b01)
        self.assertEqual(T.visible_top_candidate_mask((1, 0, 3, 4)), 0b10)
        self.assertEqual(T.visible_top_candidate_mask((0, 0, 0, 0)), 0)
        self.assertEqual(T.visible_top_candidate_mask((1, None, 3, 4)), 0b10)

        level = synthetic_level(1)
        manifest = T.level_manifest(level)
        self.assertEqual(manifest["cell_count"], 22)
        self.assertEqual(manifest["physical_states"], {"all_zero": 22})
        self.assertEqual(set(manifest["hashes"]), {
            "source_vertex_codes_sha256",
            "physical_corners_sha256",
            "collision_masks_sha256",
            "dynamic_corner_bindings_sha256",
            "render_candidate_masks_sha256",
        })


class DynamicTerrainTests(unittest.TestCase):
    def test_missing_ultimate_word_111_remains_unresolved(self) -> None:
        level = synthetic_level(1)
        level.codes[0][0] = 0x8DE

        outputs = T.sampler_outputs(object(), level, 0x8DE, 0, None)

        self.assertEqual(outputs, [None, None, None, None])
        self.assertEqual(level.unresolved_dynamic_indices, {0xDE})
        self.assertEqual(T.referenced_dynamic_word_indices(level), [111])

    def test_unresolved_floor_fails_instead_of_fabricating_zero(self) -> None:
        level = synthetic_level(12)
        a, b = 20, 10
        set_vertex(level, a, b, [0, None, 0, 0])

        with self.assertRaises(T.UnresolvedDynamicTerrain):
            level.floor_from_words(a * 8, b * 8)


class ReproducibilityTests(unittest.TestCase):
    def test_canonical_hash_is_mapping_order_independent(self) -> None:
        left = {"z": [1, 2, None], "a": {"two": 2, "one": 1}}
        right = {"a": {"one": 1, "two": 2}, "z": [1, 2, None]}

        self.assertEqual(T.canonical_sha256(left), T.canonical_sha256(right))

    def test_integer_ranges_are_canonical_and_inclusive(self) -> None:
        self.assertEqual(
            T.compact_integer_ranges([5, 1, 2, 2, 4, 9]),
            [[1, 2], [4, 5], [9, 9]],
        )

    def test_image_requires_an_explicit_local_input(self) -> None:
        with self.assertRaisesRegex(ValueError, "image path is required"):
            T.Image(None)

    def test_committed_manifest_declares_ultimate_112_word_limit(self) -> None:
        manifest = json.loads(
            (ROOT / "tools" / "course_extract" / "arcade_terrain_manifest.json").read_text()
        )
        ultimate = manifest["levels"][5]

        self.assertEqual(ultimate["name"], "ultimate")
        self.assertEqual(ultimate["dynamic"]["referenced_word_count"], 112)
        self.assertEqual(
            ultimate["dynamic"]["unresolved_word_ranges_inclusive"], [[0, 111]]
        )


if __name__ == "__main__":
    unittest.main()
