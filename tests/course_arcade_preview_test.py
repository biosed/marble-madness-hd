#!/usr/bin/env python3
"""ROM-free regression tests for build-only Practice/Beginner previews."""

from __future__ import annotations

import hashlib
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
    ROOT / "tools" / "course_extract" / "build_arcade_preview_courses.py"
)
COMPILER_PATH = ROOT / "tools" / "compile_courses.py"
EXPECTED_JSON_SHA256 = {
    "practice": "851908ceb0f0ed186122bc944db105da58ca8992a86ed217193165bfbf582705",
    "beginner": "f3adcddfba928bad1d6dcd838cb0f1cee6b0cda05dbb4d6a45c789e26cec612e",
    "manifest": "a8a371a9cce9adf51734acb2fe4527c9b32fa3bd93fc3a97b15d9ec93bfe9857",
}
EXPECTED_GENERATED_SHA256 = {
    "native_course_arcade_preview_practice.c": "22c9d9fd9d23ba288a51f78f9eae7cc4f4ad57ff91481d4a482a445feb81937d",
    "native_course_arcade_preview_practice.h": "582c75bef5460334ce3469a06cf48f034a634f4451f0b5a0312ed6c2c5d48dc6",
    "native_course_arcade_preview_beginner.c": "0209d56aff2389b7281f8676054c96520cae74e51773217d063b95793c7f2caa",
    "native_course_arcade_preview_beginner.h": "aaf3d6f948163281a441eb40de4309d05a345777dd65f0cd9e6974df6e13938e",
}
EXPECTED_CONTENT_HASHES = {
    "practice": 0x61B4740925E5A40B,
    "beginner": 0xC55DFB5534FAB531,
}


def load_module(name: str, path: Path):
    spec = importlib.util.spec_from_file_location(name, path)
    assert spec is not None and spec.loader is not None
    module = importlib.util.module_from_spec(spec)
    sys.modules[name] = module
    spec.loader.exec_module(module)
    return module


BUILDER = load_module("build_arcade_preview_courses", BUILDER_PATH)
COMPILER = load_module("compile_courses_for_arcade_preview", COMPILER_PATH)


def sha256(raw: bytes) -> str:
    return hashlib.sha256(raw).hexdigest()


class ArcadePreviewCourseTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.outputs = BUILDER.build_outputs(REVIEW_DIR)
        cls.practice = cls.outputs["practice"]
        cls.beginner = cls.outputs["beginner"]
        cls.manifest = cls.outputs["manifest"]
        cls.manifest_by_symbol = {
            level["course_symbol"]: level for level in cls.manifest["levels"]
        }

    def test_review_sources_and_component_hashes_are_pinned(self) -> None:
        self.assertEqual(
            BUILDER.STAGE_SHA256,
            {
                "practice": "c945a0891eb9f9d8d5858f4cf89b5efdd411856d55fd6d8ddbf3fa608a9173eb",
                "beginner": "5ec9b576161f3f4678c19dcb42dce10abb437edd0a8b9101649a10153f973368",
            },
        )
        self.assertEqual(
            BUILDER.NATIVE_MAP_SHA256,
            "247d5e110d71a7adf74740315aa082c0404692bbd0d2111de7eda7495167481c",
        )
        self.assertEqual(
            BUILDER.DYNAMIC_SHA256,
            "9dbe5af4f8abadd022309229b89d7693ca42544e966fedb810e5a78b8a7a9029",
        )
        source = self.manifest["source"]
        self.assertEqual(source["mapping_hashes"], BUILDER.EXPECTED_MAPPING_HASHES)
        self.assertEqual(source["terrain_hashes"], BUILDER.EXPECTED_TERRAIN_HASHES)
        self.assertEqual(
            source["bar_chain_assembled_cpu_sha256"],
            "edc5baed1f5b3359bdae5485fbd3b5d32dc61d6bad074eb054fa1918427d644c",
        )

    def test_patch_mapping_counts_and_goal_cells_are_frozen(self) -> None:
        expected = {
            "practice": (self.practice, 101, 101, 3440, 6761, (75, 65)),
            "beginner": (self.beginner, 129, 129, 4644, 11997, (111, 109)),
        }
        for name, (course, columns, rows, physical, holes, goal) in expected.items():
            with self.subTest(name=name):
                patch = course["patches"][0]
                self.assertEqual((patch["columns"], patch["rows"]), (columns, rows))
                counts = {0: 0, 1: 0, 2: 0}
                for row in patch["cell_rows"]:
                    for cell in row:
                        counts[cell[1]] += 1
                self.assertEqual(counts, {0: holes, 1: physical - 1, 2: 1})
                self.assertEqual(patch["cell_rows"][goal[1]][goal[0]][1], 2)
                self.assertEqual(course["bounds_q"][:2], [0, 0])
                self.assertEqual(
                    course["bounds_q"][3:5], [columns * 64, rows * 64]
                )
                self.assertEqual(course["bounds_q"][2], BUILDER.ZERO_SENTINEL_Q)

    def test_frozen_vectors_replace_sentinels_absolutely(self) -> None:
        expected = {
            "arcade_preview_practice": (48, [0xF040] * 9, 48, 0),
            "arcade_preview_beginner": (
                80,
                [
                    0xEFC8, 0xF048, 0x6FC8, 0xF048,
                    0x6FC8, 0xF048, 0x6FC8, 0x9A48,
                    0xF048, 0x9A48, 0x9A48, 0x9A48,
                ],
                73,
                7,
            ),
        }
        for symbol, (count, words, resolved_count, sentinel_count) in expected.items():
            with self.subTest(symbol=symbol):
                level = self.manifest_by_symbol[symbol]
                frozen = level["frozen_dynamic_state"]
                replacements = level["dynamic_binding_replacements"]
                self.assertEqual(level["dynamic_binding_count"], count)
                self.assertEqual(len(replacements), count)
                self.assertEqual(frozen["words"], words)
                self.assertEqual(
                    frozen["replacement_semantics"],
                    "absolute replacement of sentinel target; never addition",
                )
                deltas = frozen["binding_deltas_q"]
                self.assertEqual(
                    [item["replacement_q"] for item in replacements], deltas
                )
                if symbol.endswith("practice"):
                    self.assertEqual(deltas, [0] * resolved_count)
                else:
                    self.assertEqual(deltas.count(-960), 65)
                    self.assertEqual(deltas.count(-1312), 8)
                    self.assertEqual(
                        deltas.count(BUILDER.ZERO_SENTINEL_Q), sentinel_count
                    )
                course = (
                    self.practice if symbol.endswith("practice") else self.beginner
                )
                patch = course["patches"][0]
                columns = patch["columns"]
                for replacement in replacements:
                    _, cell_index, corner = replacement["target"]
                    b, a = divmod(cell_index, columns)
                    self.assertEqual(
                        patch["cell_height_rows_q32"][b][a][corner],
                        replacement["replacement_q"],
                    )
        beginner = self.manifest_by_symbol["arcade_preview_beginner"]
        self.assertEqual(beginner["frozen_dynamic_state"]["kind"], "resolved_state")
        self.assertEqual(
            beginner["frozen_dynamic_state"]["name"], "state_0"
        )
        self.assertTrue(
            any("frozen at reviewed B0" in gap for gap in beginner["known_gaps"])
        )

    def test_estimated_route_goal_and_materials_are_explicit(self) -> None:
        expected = {
            "arcade_preview_practice": (
                [
                    [1120, 1120, 0], [1440, 1440, -96],
                    [1760, 1440, -136], [2080, 1440, -168],
                    [2272, 1568, -192], [2272, 1952, -280],
                    [2400, 2272, -288], [2720, 2592, -288],
                    [3040, 2912, -312], [3296, 3232, -348],
                    [3424, 3552, -348], [3744, 3616, -348],
                    [3936, 3936, -348], [4128, 4192, -348],
                    [4448, 4192, -348], [4768, 4192, -348],
                    [4832, 4192, -348],
                ],
                [75, 65],
                218,
            ),
            "arcade_preview_beginner": (
                None,
                [111, 109],
                115,
            ),
        }
        for symbol, (positions, goal_cell, goal_radius_q) in expected.items():
            with self.subTest(symbol=symbol):
                level = self.manifest_by_symbol[symbol]
                estimated = level["estimated_gameplay"]
                if positions is None:
                    positions = estimated["route_positions_q"]
                    self.assertEqual(len(positions), 52)
                    self.assertEqual(positions[0], [1760, 864, -48])
                    self.assertEqual(positions[40], [5472, 5536, -1664])
                    self.assertEqual(positions[41], [5408, 5856, -2048])
                    self.assertEqual(positions[-1], [7136, 7008, -2144])
                else:
                    self.assertEqual(estimated["route_positions_q"], positions)
                self.assertEqual(estimated["goal_cell"], goal_cell)
                self.assertEqual(estimated["goal_radius_q"], goal_radius_q)
                self.assertIn("not arcade-authored", estimated["materials"])
                course = (
                    self.practice if symbol.endswith("practice") else self.beginner
                )
                self.assertEqual(
                    [node["position_q"] for node in course["route"]], positions
                )
                self.assertEqual(course["route"][-1]["radius_q"], goal_radius_q)
                expected_flags = [1] + [0] * (len(positions) - 2) + [2]
                self.assertEqual([node["flags"] for node in course["route"]], expected_flags)
                expected_radii = (
                    [115] + [32] * (len(positions) - 2) + [goal_radius_q]
                )
                self.assertEqual([node["radius_q"] for node in course["route"]], expected_radii)
                self.assertIn("ESTIMATED GAMEPLAY", course["name"])
        self.assertEqual(
            self.manifest["presentation"], "neutral original preview presentation only"
        )
        self.assertFalse(self.manifest["production"]["native_course_ready"])

    def test_arcade_terrain_steps_need_the_decoded_contract(self) -> None:
        steps = BUILDER.FEATURE_ARCADE_TERRAIN_STEPS
        self.assertNotEqual(self.beginner["feature_flags"] & steps, 0)
        self.assertEqual(self.practice["feature_flags"] & steps, 0)
        self.assertEqual(self.beginner["walls"], [])

        def rejected(source: dict, message: str) -> None:
            with tempfile.TemporaryDirectory() as temporary:
                root = Path(temporary)
                path = root / "course.json"
                path.write_bytes(BUILDER.canonical_bytes(source))
                with self.assertRaisesRegex(COMPILER.CourseError, message):
                    COMPILER.compile_course(path, root / "generated", False)

        with_risers = json.loads(BUILDER.canonical_bytes(self.beginner))
        with_risers["feature_flags"] |= BUILDER.FEATURE_TERRAIN_RISERS
        rejected(with_risers, "replace terrain risers")
        practice = json.loads(BUILDER.canonical_bytes(self.practice))
        practice["feature_flags"] |= steps
        rejected(practice, "replace terrain risers")

    def test_practice_has_ten_corroborated_proxies_and_beginner_has_none(self) -> None:
        practice = self.manifest_by_symbol["arcade_preview_practice"]
        beginner = self.manifest_by_symbol["arcade_preview_beginner"]
        self.assertEqual((practice["bar_proxy_count"], len(self.practice["walls"])), (10, 10))
        self.assertEqual((beginner["bar_proxy_count"], len(self.beginner["walls"])), (0, 0))
        self.assertNotEqual(
            self.practice["feature_flags"] & BUILDER.FEATURE_TERRAIN_RISERS, 0
        )
        self.assertNotEqual(
            self.practice["feature_flags"] &
            BUILDER.FEATURE_WALL_COLLISION_BOXES,
            0,
        )
        self.assertEqual(
            self.beginner["feature_flags"] & BUILDER.FEATURE_TERRAIN_RISERS, 0
        )
        provenance = practice["bar_provenance"]
        self.assertEqual(
            [item["script_address"] for item in provenance],
            [f"0x{value:05X}" for value in range(0x1DA22, 0x1DAFB, 0x18)],
        )
        self.assertEqual(
            [item["source_tag"] for item in provenance],
            ["0x1A", "0x1B", "0x1C", "0x1D", "0x1B", "0x1A", "0x1B", "0x1A", "0x1F", "0x1E"],
        )
        self.assertEqual(
            provenance[8]["inferred_visual_centerline_cells"],
            [[52, 36.5], [52, 47]],
        )
        self.assertEqual(
            provenance[8]["snapped_preview_centerline_cells"],
            [[52, 37], [52, 47]],
        )
        self.assertEqual(
            provenance[9]["inferred_visual_centerline_cells"],
            [[36.25, 51], [48, 51]],
        )
        self.assertEqual(
            provenance[9]["snapped_preview_centerline_cells"],
            [[36, 51], [48, 51]],
        )
        self.assertTrue(all(wall["type_id"] == 3 for wall in self.practice["walls"]))
        self.assertEqual([wall["flags"] for wall in self.practice["walls"]], [2, 2, 3, 3, 2, 2, 2, 2, 2, 2])
        self.assertEqual(
            [wall["winding"] for wall in self.practice["walls"]],
            [1, 0, 1, 0, 0, 1, 0, 1, 1, 0],
        )
        self.assertEqual(
            [self.practice["walls"][2]["p0_q"], self.practice["walls"][2]["p1_q"]],
            [[1536, 1056], [1792, 1056]],
        )
        self.assertEqual(
            [self.practice["walls"][3]["p0_q"], self.practice["walls"][3]["p1_q"]],
            [[1056, 1536], [1056, 1792]],
        )
        self.assertEqual(
            [wall["collision_box_q"] for wall in self.practice["walls"]],
            [
                [1536, 768, 1632, 1088],
                [768, 1536, 1088, 1632],
                [1536, 992, 1856, 1088],
                [992, 1536, 1088, 1856],
                [1536, 1536, 1856, 1632],
                [1536, 1536, 1632, 1856],
                [1920, 1536, 2240, 1632],
                [1536, 1920, 1632, 2240],
                [3328, 2336, 3440, 3104],
                [2320, 3264, 3168, 3376],
            ],
        )
        self.assertFalse(
            any("wall solver differs" in gap for gap in practice["known_gaps"])
        )

    def test_canonical_output_hashes_and_cli_are_reproducible(self) -> None:
        for name, payload in self.outputs.items():
            with self.subTest(name=name):
                self.assertEqual(
                    sha256(BUILDER.canonical_bytes(payload)), EXPECTED_JSON_SHA256[name]
                )
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary) / "preview"
            command = [sys.executable, str(BUILDER_PATH), "--out-dir", str(output)]
            environment = {**os.environ, "PYTHONDONTWRITEBYTECODE": "1"}
            subprocess.run(command, cwd=ROOT, check=True, capture_output=True, text=True, env=environment)
            for name, path in BUILDER.output_paths(output).items():
                self.assertEqual(path.read_bytes(), BUILDER.canonical_bytes(self.outputs[name]))
            subprocess.run([*command, "--check"], cwd=ROOT, check=True, capture_output=True, text=True, env=environment)

    def test_ordinary_compiler_accepts_and_generates_pinned_symbols(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            generated = root / "generated"
            for name in ("practice", "beginner"):
                course_path = root / f"arcade_preview_{name}.course.json"
                course_path.write_bytes(BUILDER.canonical_bytes(self.outputs[name]))
                source, header, parsed = COMPILER.compile_course(
                    course_path, generated, False
                )
                self.assertEqual(parsed.content_hash, EXPECTED_CONTENT_HASHES[name])
                symbol = f"native_course_arcade_preview_{name}"
                self.assertIn(f"extern const NativeCourseAsset {symbol};", header.read_text())
                self.assertIn(f"const NativeCourseAsset {symbol} = {{", source.read_text())
                COMPILER.compile_course(course_path, generated, True)
            for filename, expected in EXPECTED_GENERATED_SHA256.items():
                self.assertEqual(sha256((generated / filename).read_bytes()), expected, filename)
            for compiler_name in ("gcc", "clang"):
                compiler = shutil.which(compiler_name)
                if compiler is None:
                    continue
                for name in ("practice", "beginner"):
                    subprocess.run(
                        [
                            compiler,
                            "-std=c11",
                            "-Wall",
                            "-Wextra",
                            "-Wpedantic",
                            "-Werror",
                            "-Isrc",
                            f"-I{generated}",
                            "-c",
                            str(generated / f"native_course_arcade_preview_{name}.c"),
                            "-o",
                            str(root / f"{compiler_name}-{name}.o"),
                        ],
                        cwd=ROOT,
                        check=True,
                        capture_output=True,
                        text=True,
                    )

    def test_any_approved_source_drift_fails_closed(self) -> None:
        filenames = (*BUILDER.STAGE_FILES.values(), BUILDER.NATIVE_MAP_FILE, BUILDER.DYNAMIC_FILE)
        for filename in filenames:
            with self.subTest(filename=filename), tempfile.TemporaryDirectory() as temporary:
                review = Path(temporary) / "review"
                shutil.copytree(REVIEW_DIR, review)
                path = review / filename
                raw = bytearray(path.read_bytes())
                raw[-2] ^= 1
                path.write_bytes(raw)
                with self.assertRaisesRegex(ValueError, "approved artifact changed"):
                    BUILDER.build_outputs(review)

    def test_output_guard_rejects_production_tree_and_symlink_escape(self) -> None:
        forbidden = REVIEW_DIR / "generated-arcade-preview"
        self.assertFalse(forbidden.exists())
        with self.assertRaisesRegex(ValueError, "must stay outside"):
            BUILDER.require_nonproduction_output(forbidden)
        with tempfile.TemporaryDirectory() as temporary:
            link = Path(temporary) / "course-output"
            link.symlink_to(REVIEW_DIR, target_is_directory=True)
            with self.assertRaisesRegex(ValueError, "must stay outside"):
                BUILDER.require_nonproduction_output(link)


if __name__ == "__main__":
    unittest.main()
