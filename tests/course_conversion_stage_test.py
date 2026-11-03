#!/usr/bin/env python3
"""ROM-free tests for the Practice/Beginner conversion-stage contract."""

from __future__ import annotations

import hashlib
import importlib.util
import json
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
GENERATOR_PATH = (
    ROOT
    / "tools"
    / "course_extract"
    / "convert_practice_beginner.py"
)
SPEC = importlib.util.spec_from_file_location("convert_practice_beginner", GENERATOR_PATH)
assert SPEC is not None and SPEC.loader is not None
CONVERTER = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(CONVERTER)
T = CONVERTER.T


def synthetic_level() -> T.Level:
    header = T.Header(*([0] * 16))
    header.word14 = 0x1112
    header.word16 = 0x1314
    level = T.Level(
        index=0,
        name="practice",
        header=header,
        loader_bank=0,
        play_bank=0,
        row_offsets=[0, 0],
    )
    level.indices = [[0] * 0x16 for _ in range(2)]
    level.codes = [[0] * 0x16 for _ in range(2)]
    level.outs = [[[0, 0, 0, 0] for _ in range(0x16)] for _ in range(2)]

    a, b = T.Level.rc_to_vertex(0, 0)
    level.codes[0][0] = 0x806
    level.outs[0][0] = [None, None, None, None]
    level.unresolved_dynamic_indices = {6}
    assert level.vertex_dynamic_word_index(a, b) == 3
    return level


class ConversionContractTests(unittest.TestCase):
    def test_unresolved_corner_keeps_exact_owner_and_blocks_compilation(self) -> None:
        image = type("Image", (), {"sha256": "0" * 64})()
        stage = CONVERTER.build_stage(image, synthetic_level())

        dynamic_cells = [
            cell for cell in stage["cells"]
            if any(owner is not None for owner in cell["dynamic_corner_word_indices"])
        ]
        self.assertTrue(dynamic_cells)
        self.assertTrue(any(None in cell["physical_corners"] for cell in dynamic_cells))
        self.assertEqual(stage["dynamic_overlay"]["referenced_word_indices"], [3])
        self.assertIsNone(stage["production"]["compiler_output"])
        self.assertEqual(
            stage["conversion_contract"]["native_geometry_mapping"],
            {
                "cell_anchor_q": "[a*64,b*64]",
                "cell_size_q": 64,
                "height_delta_q": "(raw_height-0x4000)*8",
                "raw_zero_delta_q": -131072,
                "status": "established_geometry_transform_with_chosen_affine_z_origin",
            },
        )
        with self.assertRaises(CONVERTER.ConversionBlocked):
            CONVERTER.require_production_ready(stage)

    def test_unowned_unresolved_corner_is_rejected(self) -> None:
        level = synthetic_level()
        level.codes[0][0] = 0
        image = type("Image", (), {"sha256": "0" * 64})()

        with self.assertRaisesRegex(ValueError, "without runtime owners"):
            CONVERTER.build_stage(image, level)


class TrackedArtifactTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.bundle = ROOT / "data" / "courses" / "review"
        cls.manifest = json.loads(
            (cls.bundle / "conversion_manifest.json").read_text()
        )

    def test_manifest_artifact_hashes_and_dynamic_gates(self) -> None:
        self.assertEqual(
            self.manifest["native_course_compiler"]["status"], "blocked"
        )
        self.assertIsNone(self.manifest["native_course_compiler"]["output"])
        expected = {
            "practice": (3440, 20, 48, list(range(9))),
            "beginner": (4644, 30, 80, list(range(12))),
        }
        for record in self.manifest["levels"]:
            path = self.bundle / record["artifact"]
            self.assertEqual(
                hashlib.sha256(path.read_bytes()).hexdigest(),
                record["artifact_sha256"],
            )
            stage = json.loads(path.read_text())
            count, affected, bindings, words = expected[record["name"]]
            self.assertEqual(stage["summary"]["cell_count"], count)
            self.assertEqual(stage["dynamic_overlay"]["affected_cell_count"], affected)
            self.assertEqual(stage["dynamic_overlay"]["corner_binding_count"], bindings)
            self.assertEqual(stage["dynamic_overlay"]["referenced_word_indices"], words)
            self.assertFalse(stage["production"]["native_course_ready"])
            self.assertIsNone(
                stage["conversion_contract"]["marble_camera_collision_scale"]
            )
            expected_start = (
                {"player_1": "unresolved_dynamic", "player_2": "unresolved_dynamic"}
                if record["name"] == "practice"
                else {"player_1": "static_nonzero", "player_2": "static_nonzero"}
            )
            self.assertEqual(stage["start_support_status"], expected_start)

    def test_legacy_candidate_rejection_audit_is_fail_closed(self) -> None:
        expected = {
            "practice": {
                "candidate_cells": 1840,
                "dynamic_affected_cell_extent": [15, 15, 18, 19],
                "dynamic_affected_cells": 20,
                "dynamic_default_zero_omissions": 0,
                "dynamic_start_players": ["player_1", "player_2"],
                "dynamic_vertex_references": 12,
                "exact_shared_cells": 1773,
                "exterior_mixed_zero_cells": 67,
                "static_all_zero_omissions": 1667,
            },
            "beginner": {
                "candidate_cells": 2457,
                "dynamic_affected_cell_extent": [60, 55, 65, 59],
                "dynamic_affected_cells": 30,
                "dynamic_default_zero_omissions": 4,
                "dynamic_start_players": [],
                "dynamic_vertex_references": 20,
                "exact_shared_cells": 2416,
                "exterior_mixed_zero_cells": 41,
                "static_all_zero_omissions": 2224,
            },
        }
        for record in self.manifest["levels"]:
            audit = record["rejected_legacy_candidate_audit"]
            for key, value in expected[record["name"]].items():
                self.assertEqual(audit[key], value, f"{record['name']} {key}")
            self.assertEqual(audit["shared_cells"], audit["exact_shared_cells"])
            self.assertEqual(
                audit["exterior_total_cells"], audit["exterior_mixed_zero_cells"]
            )
            self.assertEqual(
                audit["rejection"],
                "bakes_runtime_words_and_does_not_match_full_physical_domain",
            )

    def test_stage_excludes_unapproved_metadata(self) -> None:
        forbidden = {
            "anchors", "bars", "fascia", "materials", "objects",
            "play_band", "region_lines", "regions", "route", "walls",
        }
        for record in self.manifest["levels"]:
            stage = json.loads((self.bundle / record["artifact"]).read_text())
            self.assertTrue(forbidden.isdisjoint(stage))
            for cell in stage["cells"]:
                self.assertEqual(set(cell), {
                    "a", "b", "collision_triangle_mask",
                    "dynamic_corner_word_indices", "native_corner_deltas_q",
                    "physical_corners",
                    "physical_state", "visible_top_candidate_mask",
                })
                for raw, delta in zip(
                    cell["physical_corners"], cell["native_corner_deltas_q"]
                ):
                    self.assertEqual(
                        delta,
                        None if raw is None else (raw - 0x4000) * 8,
                    )


if __name__ == "__main__":
    unittest.main()
