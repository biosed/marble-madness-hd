#!/usr/bin/env python3
"""ROM-free generation and mutation tests for arcade dynamic sidecars."""

from __future__ import annotations

import copy
import hashlib
import importlib.util
import json
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
REVIEW = ROOT / "data" / "courses" / "review"
BUILDER_PATH = ROOT / "tools" / "course_extract" / "build_arcade_preview_courses.py"
COMPILER_PATH = ROOT / "tools" / "compile_courses.py"
SIDECAR_PATH = ROOT / "tools" / "course_extract" / "compile_arcade_dynamic_sidecars.py"
EXPECTED_OUTPUT_SHA256 = {
    "native_course_arcade_dynamic_sidecars.c": "7155dd21a666cc348586943d94cbe63a7517b358d876f60f9e1e37f6f06653a5",
    "native_course_arcade_dynamic_sidecars.h": "613ea97b325889dcc6007b907e96d31474f3d11ddc5173bd930816b6636009b1",
}


def load_module(name: str, path: Path):
    spec = importlib.util.spec_from_file_location(name, path)
    assert spec is not None and spec.loader is not None
    module = importlib.util.module_from_spec(spec)
    sys.modules[name] = module
    spec.loader.exec_module(module)
    return module


BUILDER = load_module("arcade_dynamic_preview_builder", BUILDER_PATH)
COURSE_COMPILER = load_module("compile_courses", COMPILER_PATH)
SIDECAR = load_module("compile_arcade_dynamic_sidecars", SIDECAR_PATH)


def sha256(raw: bytes) -> str:
    return hashlib.sha256(raw).hexdigest()


class ArcadeDynamicCompilerTests(unittest.TestCase):
    def generate(self, root: Path):
        preview = root / "review" / "arcade_preview"
        generated = root / "generated" / "arcade_preview"
        outputs = BUILDER.build_outputs(REVIEW)
        preview.mkdir(parents=True)
        paths = BUILDER.output_paths(preview)
        for name, payload in outputs.items():
            paths[name].write_bytes(BUILDER.canonical_bytes(payload))
        for name in ("practice", "beginner"):
            COURSE_COMPILER.compile_course(paths[name], generated, False)
        source, header, levels = SIDECAR.compile_sidecars(
            REVIEW / "arcade_practice_beginner.dynamic.json",
            REVIEW / "arcade_practice_beginner.native-map.json",
            paths["practice"], paths["beginner"], generated, False,
        )
        return paths, generated, source, header, levels

    def test_clean_regeneration_has_pinned_identity_and_order(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            paths, generated, source, header, levels = self.generate(Path(temporary))
            self.assertEqual(
                [(level.name, level.identity, len(level.bindings), len(level.variants)) for level in levels],
                [
                    ("practice", 0x74C64CA964160D64, 48, 224),
                    ("beginner", 0x8577421BF6803C09, 80, 668),
                ],
            )
            dynamic = json.loads((REVIEW / "arcade_practice_beginner.dynamic.json").read_text())
            by_name = {level["name"]: level for level in dynamic["levels"]}
            for compiled in levels:
                review = by_name[compiled.name]
                vectors = [*review["resolved_states"], *review["startup_vectors"]]
                for binding_index, binding in enumerate(compiled.bindings):
                    expected = []
                    seen = set()
                    for vector in vectors:
                        raw = vector["words"][binding.word_index]
                        if raw not in seen:
                            seen.add(raw)
                            expected.append((raw, vector["binding_deltas_q"][binding_index]))
                    actual = [
                        (variant.raw_word, variant.delta_q)
                        for variant in compiled.variants[
                            binding.variant_offset:binding.variant_offset + binding.variant_count
                        ]
                    ]
                    self.assertEqual(actual, expected)
            for filename, expected in EXPECTED_OUTPUT_SHA256.items():
                self.assertEqual(sha256((generated / filename).read_bytes()), expected)
            SIDECAR.compile_sidecars(
                REVIEW / "arcade_practice_beginner.dynamic.json",
                REVIEW / "arcade_practice_beginner.native-map.json",
                paths["practice"], paths["beginner"], generated, True,
            )
            self.assertIn("NATIVE_ARCADE_PRACTICE_DYNAMIC_IDENTITY", header.read_text())
            self.assertIn(".binding_count = 80", source.read_text())

    def test_generated_output_mutation_fails_check_then_regenerates(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            paths, generated, source, _, _ = self.generate(Path(temporary))
            source.write_text(source.read_text().replace("0x74c64ca964160d64", "0x74c64ca964160d65", 1))
            with self.assertRaisesRegex(SIDECAR.SidecarError, "missing or stale"):
                SIDECAR.compile_sidecars(
                    REVIEW / "arcade_practice_beginner.dynamic.json",
                    REVIEW / "arcade_practice_beginner.native-map.json",
                    paths["practice"], paths["beginner"], generated, True,
                )
            SIDECAR.compile_sidecars(
                REVIEW / "arcade_practice_beginner.dynamic.json",
                REVIEW / "arcade_practice_beginner.native-map.json",
                paths["practice"], paths["beginner"], generated, False,
            )
            self.assertEqual(sha256(source.read_bytes()), EXPECTED_OUTPUT_SHA256[source.name])

    def test_every_input_is_sha_pinned(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            paths, generated, _, _, _ = self.generate(root / "clean")
            sources = [
                REVIEW / "arcade_practice_beginner.dynamic.json",
                REVIEW / "arcade_practice_beginner.native-map.json",
                paths["practice"], paths["beginner"],
            ]
            for index, source in enumerate(sources):
                with self.subTest(source=source.name):
                    copies = [root / f"input-{index}-{item.name}" for item in sources]
                    for original, destination in zip(sources, copies):
                        shutil.copyfile(original, destination)
                    raw = bytearray(copies[index].read_bytes())
                    raw[-2] ^= 1
                    copies[index].write_bytes(raw)
                    with self.assertRaisesRegex(SIDECAR.SidecarError, "SHA-256"):
                        SIDECAR.compile_sidecars(
                            copies[0], copies[1], copies[2], copies[3],
                            generated, False,
                        )

    def test_duplicate_json_keys_and_semantic_mutations_fail_closed(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            duplicate = Path(temporary) / "duplicate.json"
            raw = b'{"format":"one","format":"two"}\n'
            duplicate.write_bytes(raw)
            with self.assertRaisesRegex(SIDECAR.SidecarError, "duplicate JSON key"):
                SIDECAR.load_pinned_json(duplicate, sha256(raw))

            dynamic = SIDECAR.load_pinned_json(
                REVIEW / "arcade_practice_beginner.dynamic.json", SIDECAR.DYNAMIC_SHA256
            )
            native_map = SIDECAR.load_pinned_json(
                REVIEW / "arcade_practice_beginner.native-map.json", SIDECAR.NATIVE_MAP_SHA256
            )
            preview = Path(temporary) / "preview"
            outputs = BUILDER.build_outputs(REVIEW)
            preview.mkdir()
            paths = BUILDER.output_paths(preview)
            for name, payload in outputs.items():
                paths[name].write_bytes(BUILDER.canonical_bytes(payload))

            duplicate_map = copy.deepcopy(native_map["levels"][0])
            duplicate_dynamic = copy.deepcopy(dynamic["levels"][0])
            duplicate_map["dynamic_bindings"][1].update(
                duplicate_map["dynamic_bindings"][0]
            )
            duplicate_map["dynamic_bindings"][1]["binding_id"] = 1
            for source_key, target_key in (
                ("review_a", "a"), ("review_b", "b"),
                ("word_index", "word_index"),
                ("corner_index", "native_corner_index"),
                ("decode_lane", "decode_lane"),
            ):
                duplicate_dynamic["bindings"][1][target_key] = (
                    duplicate_map["dynamic_bindings"][1][source_key]
                )
            with self.assertRaisesRegex(SIDECAR.SidecarError, "duplicate patch/cell/corner"):
                SIDECAR.build_level("practice", duplicate_dynamic, duplicate_map, paths["practice"])

            conflicting = copy.deepcopy(dynamic["levels"][0])
            conflicting["resolved_states"][1]["words"][0] = (
                conflicting["resolved_states"][0]["words"][0]
            )
            with self.assertRaisesRegex(SIDECAR.SidecarError, "conflicting deltas"):
                SIDECAR.build_level(
                    "practice", conflicting, native_map["levels"][0], paths["practice"]
                )

    def test_generated_c_is_portable_under_available_compilers(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            _, generated, source, _, _ = self.generate(Path(temporary))
            for compiler_name in ("gcc", "clang"):
                compiler = shutil.which(compiler_name)
                if compiler is None:
                    continue
                subprocess.run(
                    [compiler, "-std=c11", "-Wall", "-Wextra", "-Wpedantic", "-Werror",
                     "-Isrc", f"-I{generated}", "-c", str(source),
                     "-o", str(Path(temporary) / f"{compiler_name}.o")],
                    cwd=ROOT, check=True, capture_output=True, text=True,
                )


if __name__ == "__main__":
    unittest.main()
