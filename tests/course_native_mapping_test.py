#!/usr/bin/env python3
"""ROM-free checks for stable review-to-native course cell identities."""

from __future__ import annotations

import hashlib
import importlib.util
import json
import shutil
import tempfile
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
REVIEW_DIR = ROOT / "data" / "courses" / "review"
MAPPER_PATH = (
    ROOT / "tools" / "course_extract" / "promote_review_native_map.py"
)
OUTPUT = REVIEW_DIR / "arcade_practice_beginner.native-map.json"

SPEC = importlib.util.spec_from_file_location("promote_review_native_map", MAPPER_PATH)
assert SPEC is not None and SPEC.loader is not None
MAPPER = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MAPPER)

EXPECTED_SHA256 = "247d5e110d71a7adf74740315aa082c0404692bbd0d2111de7eda7495167481c"
EXPECTED_MAPPING_HASHES = {
    "practice": (
        "602ea0bdcd07fb92cf4982bc7f5ebb01780f5c938b2ac07a547a30eb976aec12",
        "0bc759cfee56b5593c696a55c1da2e831d37f4029343fcf188a079b4f8ec2dec",
        "9cdabe76aed1d0eb9c4190a0c2e630534d68afac8021d6aaf8490d0c4587c9cd",
    ),
    "beginner": (
        "8df4dea8d6be883e9848f64d5d80b73a7ab1910036a184b12255cf3de6d180ab",
        "e180623eca9ba9d0e53d74a57697237a730cf41b15c22830c313eaf4c9c86669",
        "1d5146fcc5b38d36205a8758e22e71763b2c00c0668307c16cad5ea2dae42b88",
    ),
}


class NativeMappingTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.raw = OUTPUT.read_bytes()
        cls.payload = json.loads(cls.raw)
        cls.levels = {level["name"]: level for level in cls.payload["levels"]}

    def test_tracked_output_is_canonical_and_reproducible(self) -> None:
        self.assertEqual(hashlib.sha256(self.raw).hexdigest(), EXPECTED_SHA256)
        self.assertEqual(
            self.raw,
            MAPPER.canonical_bytes(MAPPER.build_payload(REVIEW_DIR)),
        )

    def test_cells_have_stable_unique_native_ids(self) -> None:
        expected = {
            "practice": (101, 101, 3440, 6761),
            "beginner": (129, 129, 4644, 11997),
        }
        for name, (columns, rows, count, reserved) in expected.items():
            level = self.levels[name]
            layout = level["native_patch_contract"]
            self.assertEqual(layout["patch_id"], 0)
            self.assertEqual(layout["origin_cell"], [0, 0])
            self.assertEqual(layout["origin_xy_q"], [0, 0])
            self.assertEqual(layout["cell_size_q"], 64)
            self.assertEqual((layout["columns"], layout["rows"]), (columns, rows))
            self.assertEqual(layout["patch_cell_capacity"], columns * rows)
            self.assertEqual(level["summary"]["mapped_review_cell_count"], count)
            self.assertEqual(
                level["summary"]["mapped_review_corner_count"], count * 4
            )
            self.assertEqual(
                level["summary"]["unmapped_reserved_patch_cells"], reserved
            )
            native_ids = set()
            review_ids = set()
            for cell in level["cell_map"]:
                self.assertEqual(cell["patch_id"], 0)
                self.assertEqual(
                    cell["cell_index"],
                    cell["review_b"] * columns + cell["review_a"],
                )
                native_ids.add((cell["patch_id"], cell["cell_index"]))
                review_ids.add((cell["review_a"], cell["review_b"]))
            self.assertEqual(len(native_ids), count)
            self.assertEqual(len(review_ids), count)
            corner_contract = level["corner_index_contract"]
            self.assertEqual(
                corner_contract,
                {
                    "native_corner_order": ["P00", "P10", "P01", "P11"],
                    "review_corner_order": ["P00", "P10", "P11", "P01"],
                    "review_to_native_corner_index": [0, 1, 3, 2],
                },
            )
            corner_targets = {
                (cell["patch_id"], cell["cell_index"], native_corner)
                for cell in level["cell_map"]
                for native_corner in corner_contract[
                    "review_to_native_corner_index"
                ]
            }
            self.assertEqual(len(corner_targets), count * 4)

    def test_exact_dynamic_fanout_maps_one_to_one(self) -> None:
        expected_counts = {"practice": 48, "beginner": 80}
        native_corner_map = (0, 1, 3, 2)
        decode_lane_map = (1, 0, 3, 2)
        for name, count in expected_counts.items():
            level = self.levels[name]
            columns = level["native_patch_contract"]["columns"]
            bindings = level["dynamic_bindings"]
            self.assertEqual(len(bindings), count)
            self.assertEqual([item["binding_id"] for item in bindings], list(range(count)))
            review_targets = set()
            native_targets = set()
            for binding in bindings:
                review_corner = binding["review_corner_index"]
                review_targets.add((
                    binding["review_a"], binding["review_b"], review_corner
                ))
                native_targets.add((
                    binding["patch_id"], binding["cell_index"],
                    binding["corner_index"],
                ))
                self.assertEqual(binding["patch_id"], 0)
                self.assertEqual(
                    binding["cell_index"],
                    binding["review_b"] * columns + binding["review_a"],
                )
                self.assertEqual(
                    binding["corner_index"], native_corner_map[review_corner]
                )
                self.assertEqual(
                    binding["decode_lane"], decode_lane_map[review_corner]
                )
            self.assertEqual(len(review_targets), count)
            self.assertEqual(len(native_targets), count)

    def test_mapping_hashes_and_production_gate_are_frozen(self) -> None:
        self.assertEqual(
            self.payload["source"]["conversion_manifest_sha256"],
            MAPPER.CONVERSION_MANIFEST_SHA256,
        )
        self.assertEqual(
            self.payload["source"]["dynamic_review_sha256"],
            MAPPER.DYNAMIC_REVIEW_SHA256,
        )
        for name, (
            cell_hash,
            corner_hash,
            binding_hash,
        ) in EXPECTED_MAPPING_HASHES.items():
            self.assertEqual(
                self.levels[name]["mapping_hashes"],
                {
                    "cell_map_sha256": cell_hash,
                    "cell_corner_targets_sha256": corner_hash,
                    "dynamic_bindings_sha256": binding_hash,
                },
            )
        self.assertEqual(
            self.payload["production"],
            {
                "asset_content_hash": None,
                "native_course_ready": False,
                "native_level_wired": False,
                "renderer_live_vertices_wired": False,
                "runtime_sidecar_ready": False,
                "status": "review_cell_identity_map_only",
            },
        )

    def test_changed_evidence_fails_closed(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            review = Path(temporary) / "review"
            shutil.copytree(REVIEW_DIR, review)
            stage_path = review / "arcade_practice.course-stage.json"
            stage = json.loads(stage_path.read_text())
            stage["cells"][0]["a"] += 1
            stage_path.write_bytes(MAPPER.canonical_bytes(stage))
            with self.assertRaisesRegex(ValueError, "approved artifact changed"):
                MAPPER.build_payload(review)

        with tempfile.TemporaryDirectory() as temporary:
            review = Path(temporary) / "review"
            shutil.copytree(REVIEW_DIR, review)
            dynamic_path = review / MAPPER.DYNAMIC_REVIEW_NAME
            dynamic = json.loads(dynamic_path.read_text())
            dynamic["levels"][0]["bindings"][0]["word_index"] += 1
            dynamic_path.write_bytes(MAPPER.canonical_bytes(dynamic))
            with self.assertRaisesRegex(ValueError, "approved artifact changed"):
                MAPPER.build_payload(review)


if __name__ == "__main__":
    unittest.main()
