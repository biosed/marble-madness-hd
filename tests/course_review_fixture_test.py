#!/usr/bin/env python3
"""ROM-free tests for the incomplete Practice terrain review fixture."""

from __future__ import annotations

import importlib.util
import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
REVIEW_DIR = ROOT / "data" / "courses" / "review"
BUILDER_PATH = (
    ROOT / "tools" / "course_extract" / "build_practice_review_fixture.py"
)
COMPILER_PATH = ROOT / "tools" / "compile_courses.py"
EXPECTED_FIXTURE_SHA256 = (
    "b92480ccc46638f98125e4c8a8d67bae406bcd8768d4d30c4f5db80dc859e474"
)


def load_module(name: str, path: Path):
    spec = importlib.util.spec_from_file_location(name, path)
    assert spec is not None and spec.loader is not None
    module = importlib.util.module_from_spec(spec)
    sys.modules[name] = module
    spec.loader.exec_module(module)
    return module


BUILDER = load_module("build_practice_review_fixture", BUILDER_PATH)
COMPILER = load_module("compile_courses_for_review_fixture", COMPILER_PATH)


def effective_mask(corners: list[int], authored: int) -> int:
    # Compiler/native diagonal-0 topology: P00,P10,P01,P11 native order.
    triangle_corners = ((0, 1, 3), (0, 3, 2))
    result = authored
    for subindex, indices in enumerate(triangle_corners):
        if result & (1 << subindex) and any(
            corners[index] == BUILDER.ZERO_SENTINEL_Q for index in indices
        ):
            result &= ~(1 << subindex)
    return result


class PracticeReviewFixtureTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.payload = BUILDER.build_payload(REVIEW_DIR)
        cls.course = cls.payload["course"]
        cls.patch = cls.course["patches"][0]
        cls.stage = json.loads((REVIEW_DIR / BUILDER.STAGE_NAME).read_text())
        cls.stage_by_coordinate = {
            (cell["a"], cell["b"]): cell for cell in cls.stage["cells"]
        }

    def test_review_gate_and_provenance_are_explicit(self) -> None:
        self.assertEqual(
            BUILDER.sha256(BUILDER.canonical_bytes(self.payload)),
            EXPECTED_FIXTURE_SHA256,
        )
        self.assertEqual(
            self.payload["production"],
            {
                "native_course_ready": False,
                "native_level_wired": False,
                "production_compiler_expected": "reject_missing_route_and_goal",
                "renderer_live_vertices_wired": False,
                "runtime_sidecar_ready": False,
                "status": "review_terrain_fixture_only",
            },
        )
        self.assertEqual(
            self.payload["source"]["stage_artifact_sha256"],
            BUILDER.STAGE_SHA256,
        )
        self.assertEqual(
            self.payload["source"]["native_map_sha256"],
            BUILDER.NATIVE_MAP_SHA256,
        )
        self.assertEqual(
            self.payload["source"]["dynamic_review_sha256"],
            BUILDER.DYNAMIC_SHA256,
        )
        self.assertEqual(
            self.payload["source"]["terrain_hashes"],
            BUILDER.EXPECTED_TERRAIN_HASHES,
        )
        self.assertEqual(
            self.payload["source"]["mapping_hashes"],
            BUILDER.EXPECTED_MAPPING_HASHES,
        )

    def test_patch_materializes_stable_cells_and_reserved_holes(self) -> None:
        self.assertEqual(self.patch["id"], 0)
        self.assertEqual(
            (self.patch["columns"], self.patch["rows"], self.patch["cell_size_q"]),
            (101, 101, 64),
        )
        physical = 0
        holes = 0
        for b, row in enumerate(self.patch["cell_rows"]):
            for a, cell in enumerate(row):
                index = b * self.patch["columns"] + a
                self.assertEqual(index, b * 101 + a)
                if (a, b) in self.stage_by_coordinate:
                    self.assertEqual(cell, [0, 1, 3, 0])
                    physical += 1
                else:
                    self.assertEqual(cell, [0, 0, 0, 0])
                    self.assertEqual(
                        self.patch["cell_height_rows_q32"][b][a],
                        [BUILDER.ZERO_SENTINEL_Q] * 4,
                    )
                    self.assertEqual(self.patch["render_triangle_rows"][b][a], 0)
                    holes += 1
        self.assertEqual((physical, holes), (3440, 6761))

    def test_fixture_does_not_invent_gameplay_or_presentation_semantics(self) -> None:
        self.assertEqual(self.course["anchors"], [])
        self.assertEqual(self.course["route"], [])
        self.assertEqual(self.course["walls"], [])
        self.assertEqual(len(self.course["types"]), 2)
        self.assertEqual(self.course["types"][0]["name"], "void")
        self.assertEqual(
            self.course["types"][1],
            {
                "flags": 3,
                "id": 1,
                "material_id": 0,
                "name": "review_neutral_stone",
                "render_style_id": 1,
                "wall_height_q": 0,
            },
        )
        self.assertFalse(
            any(type_record["flags"] & 8 for type_record in self.course["types"])
        )

    def test_native_corner_order_and_conservative_render_masks(self) -> None:
        state_counts: dict[str, int] = {}
        for (a, b), stage_cell in self.stage_by_coordinate.items():
            review = stage_cell["native_corner_deltas_q"]
            expected = [
                BUILDER.ZERO_SENTINEL_Q if review[0] is None else review[0],
                BUILDER.ZERO_SENTINEL_Q if review[1] is None else review[1],
                BUILDER.ZERO_SENTINEL_Q if review[3] is None else review[3],
                BUILDER.ZERO_SENTINEL_Q if review[2] is None else review[2],
            ]
            actual = self.patch["cell_height_rows_q32"][b][a]
            self.assertEqual(actual, expected, (a, b))
            self.assertEqual(self.patch["render_triangle_rows"][b][a], 3)
            self.assertEqual(
                effective_mask(actual, 3),
                stage_cell["visible_top_candidate_mask"],
                (a, b),
            )
            state = stage_cell["physical_state"]
            state_counts[state] = state_counts.get(state, 0) + 1
        self.assertEqual(state_counts, self.stage["summary"]["physical_states"])

    def test_all_dynamic_targets_are_unique_sentinel_base_corners(self) -> None:
        bindings = self.payload["dynamic_bindings"]
        self.assertEqual(len(bindings), 48)
        self.assertEqual(
            [binding["binding_id"] for binding in bindings], list(range(48))
        )
        targets = set()
        words = set()
        for binding in bindings:
            self.assertEqual(binding["patch_id"], 0)
            self.assertEqual(
                binding["cell_index"],
                binding["review_b"] * 101 + binding["review_a"],
            )
            target = (
                binding["patch_id"],
                binding["cell_index"],
                binding["corner_index"],
            )
            targets.add(target)
            words.add(binding["word_index"])
            self.assertEqual(
                self.patch["cell_height_rows_q32"][binding["review_b"]][
                    binding["review_a"]
                ][binding["corner_index"]],
                BUILDER.ZERO_SENTINEL_Q,
            )
        self.assertEqual(len(targets), 48)
        self.assertEqual(words, set(range(9)))

    def test_cli_requires_explicit_output_and_is_reproducible(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary) / "practice.review-fixture.json"
            command = [sys.executable, str(BUILDER_PATH), "--out", str(output)]
            subprocess.run(
                command,
                cwd=ROOT,
                check=True,
                capture_output=True,
                text=True,
                env={**os.environ, "PYTHONDONTWRITEBYTECODE": "1"},
            )
            raw = output.read_bytes()
            self.assertEqual(raw, BUILDER.canonical_bytes(self.payload))
            subprocess.run(
                [*command, "--check"],
                cwd=ROOT,
                check=True,
                capture_output=True,
                text=True,
                env={**os.environ, "PYTHONDONTWRITEBYTECODE": "1"},
            )
            self.assertEqual(
                [p.resolve() for p in Path(temporary).iterdir()],
                [output.resolve()],
            )

    def test_cli_refuses_the_production_course_tree(self) -> None:
        forbidden = REVIEW_DIR / "practice.review-fixture.generated.json"
        self.assertFalse(forbidden.exists())
        result = subprocess.run(
            [sys.executable, str(BUILDER_PATH), "--out", str(forbidden)],
            cwd=ROOT,
            check=False,
            capture_output=True,
            text=True,
            env={**os.environ, "PYTHONDONTWRITEBYTECODE": "1"},
        )
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("must stay outside", result.stderr)
        self.assertFalse(forbidden.exists())

    def test_production_compiler_rejects_only_at_known_route_gate(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            candidate = root / "practice-review.course.json"
            candidate.write_bytes(BUILDER.canonical_bytes(self.course))
            # Canonical/schema parsing reaches the deliberately absent route;
            # no fake finish or route is introduced to make this pass.
            with self.assertRaisesRegex(
                COMPILER.CourseError,
                r"\$\.route: at least start and goal route nodes are required",
            ):
                COMPILER.compile_course(candidate, root / "generated", False)
            self.assertFalse((root / "generated").exists())

    def test_any_approved_source_drift_fails_closed(self) -> None:
        for filename in (
            BUILDER.STAGE_NAME,
            BUILDER.NATIVE_MAP_NAME,
            BUILDER.DYNAMIC_NAME,
        ):
            with self.subTest(filename=filename), tempfile.TemporaryDirectory() as temporary:
                review = Path(temporary) / "review"
                shutil.copytree(REVIEW_DIR, review)
                path = review / filename
                raw = bytearray(path.read_bytes())
                raw[-2] ^= 1
                path.write_bytes(raw)
                with self.assertRaisesRegex(ValueError, "approved artifact changed"):
                    BUILDER.build_payload(review)


if __name__ == "__main__":
    unittest.main()
