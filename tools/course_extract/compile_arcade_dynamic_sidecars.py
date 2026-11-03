#!/usr/bin/env python3
"""Compile pinned ROM-free arcade dynamic review data to native C sidecars.

This compiler consumes only tracked review JSON plus the deterministic preview
course JSON produced by build_arcade_preview_courses.py.  It never reads a ROM,
an emulator log, or a local analysis database.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import sys
from dataclasses import dataclass
from pathlib import Path
from typing import Any, NoReturn, Sequence


ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import compile_courses  # noqa: E402


DYNAMIC_SHA256 = "9dbe5af4f8abadd022309229b89d7693ca42544e966fedb810e5a78b8a7a9029"
NATIVE_MAP_SHA256 = "247d5e110d71a7adf74740315aa082c0404692bbd0d2111de7eda7495167481c"
COURSE_SHA256 = {
    "practice": "851908ceb0f0ed186122bc944db105da58ca8992a86ed217193165bfbf582705",
    "beginner": "f3adcddfba928bad1d6dcd838cb0f1cee6b0cda05dbb4d6a45c789e26cec612e",
}
COURSE_CONTENT_HASH = {
    "practice": 0x61B4740925E5A40B,
    "beginner": 0xC55DFB5534FAB531,
}
MAPPING_HASH = {
    "practice": "9cdabe76aed1d0eb9c4190a0c2e630534d68afac8021d6aaf8490d0c4587c9cd",
    "beginner": "1d5146fcc5b38d36205a8758e22e71763b2c00c0668307c16cad5ea2dae42b88",
}
EXPECTED_COUNTS = {
    "practice": (48, 224, 6, 9),
    "beginner": (80, 668, 7, 12),
}
EXPECTED_IDENTITY = {
    "practice": 0x74C64CA964160D64,
    "beginner": 0x8577421BF6803C09,
}
ACTIVATION = {"streamed": 1, "setup_streamed": 2}
STEP_OP = {
    "hold": 0,
    "trigger_once": 1,
    "animate": 2,
    "jump": 3,
    "delete_freeze": 4,
}
FNV_OFFSET = 14695981039346656037
FNV_PRIME = 1099511628211
U64_MASK = (1 << 64) - 1


class SidecarError(ValueError):
    pass


def fail(path: str, message: str) -> NoReturn:
    raise SidecarError(f"{path}: {message}")


def reject_float(text: str) -> NoReturn:
    raise SidecarError(f"numeric value {text!r} is not an integer")


def reject_constant(text: str) -> NoReturn:
    raise SidecarError(f"non-finite numeric constant {text!r} is forbidden")


def reject_duplicate_keys(pairs: list[tuple[str, Any]]) -> dict[str, Any]:
    result: dict[str, Any] = {}
    for key, value in pairs:
        if key in result:
            raise SidecarError(f"duplicate JSON key {key!r}")
        result[key] = value
    return result


def load_pinned_json(path: Path, expected_sha256: str) -> dict[str, Any]:
    try:
        raw = path.read_bytes()
    except OSError as error:
        raise SidecarError(f"cannot read {path}: {error}") from error
    actual = hashlib.sha256(raw).hexdigest()
    if actual != expected_sha256:
        raise SidecarError(
            f"{path}: SHA-256 {actual} does not match pinned {expected_sha256}"
        )
    try:
        value = json.loads(
            raw,
            object_pairs_hook=reject_duplicate_keys,
            parse_float=reject_float,
            parse_constant=reject_constant,
        )
    except (json.JSONDecodeError, UnicodeDecodeError, SidecarError) as error:
        raise SidecarError(f"{path}: {error}") from error
    if not isinstance(value, dict):
        raise SidecarError(f"{path}: top-level value must be an object")
    return value


def integer(value: Any, path: str, low: int, high: int) -> int:
    if isinstance(value, bool) or not isinstance(value, int):
        fail(path, "expected an integer")
    if value < low or value > high:
        fail(path, f"{value} is outside [{low}, {high}]")
    return value


def sequence(value: Any, path: str) -> list[Any]:
    if not isinstance(value, list):
        fail(path, "expected an array")
    return value


def keyed_levels(document: dict[str, Any], path: str) -> dict[str, dict[str, Any]]:
    levels = sequence(document.get("levels"), f"{path}.levels")
    result: dict[str, dict[str, Any]] = {}
    for index, level in enumerate(levels):
        if not isinstance(level, dict) or level.get("name") not in ("practice", "beginner"):
            fail(f"{path}.levels[{index}]", "expected Practice or Beginner object")
        name = level["name"]
        if name in result:
            fail(f"{path}.levels[{index}].name", f"duplicate {name}")
        result[name] = level
    if tuple(result) != ("practice", "beginner"):
        fail(f"{path}.levels", "must contain Practice then Beginner")
    return result


@dataclass(frozen=True)
class Step:
    op: int
    flags: int
    duration: int
    first_state: int
    last_state: int
    rate: int
    target: int


@dataclass(frozen=True)
class Binding:
    patch_id: int
    cell_index: int
    word_index: int
    corner_index: int
    decode_lane: int
    variant_offset: int
    variant_count: int


@dataclass(frozen=True)
class Variant:
    raw_word: int
    delta_q: int


@dataclass(frozen=True)
class Level:
    name: str
    symbol: str
    course_id: int
    asset_hash: int
    activation: int
    program_id: int
    stream_min: int
    stream_max: int
    trigger_x: int
    trigger_y: int
    trigger_width: int
    trigger_height: int
    state_words: tuple[tuple[int, ...], ...]
    steps: tuple[Step, ...]
    bindings: tuple[Binding, ...]
    variants: tuple[Variant, ...]
    identity: int = 0


def parse_steps(raw_steps: Any, state_count: int, path: str) -> tuple[tuple[Step, ...], tuple[int, int, int, int]]:
    steps: list[Step] = []
    trigger = (0, 0, 0, 0)
    for index, raw in enumerate(sequence(raw_steps, path)):
        item_path = f"{path}[{index}]"
        if not isinstance(raw, dict) or raw.get("op") not in STEP_OP:
            fail(item_path, "unknown step operation")
        op_name = raw["op"]
        allowed = {
            "hold": {"bodies", "op"},
            "trigger_once": {"op", "players", "rect"},
            "animate": {"first", "last", "op", "rate_bodies", "repeat_start"},
            "jump": {"op", "target_step"},
            "delete_freeze": {"op"},
        }[op_name]
        if set(raw) != allowed:
            fail(item_path, f"step keys must be {sorted(allowed)}")
        flags = duration = rate = target = 0
        first_state = last_state = 0
        if op_name == "hold":
            duration = integer(raw["bodies"], item_path + ".bodies", 1, 65535)
        elif op_name == "trigger_once":
            if raw["players"] != "either" or trigger != (0, 0, 0, 0):
                fail(item_path, "only one either-player trigger is supported")
            rect = sequence(raw["rect"], item_path + ".rect")
            if len(rect) != 4:
                fail(item_path + ".rect", "expected four integers")
            trigger = tuple(
                integer(value, f"{item_path}.rect[{i}]", -32768 if i < 2 else 1, 32767 if i < 2 else 65535)
                for i, value in enumerate(rect)
            )
        elif op_name == "animate":
            first_state = integer(raw["first"], item_path + ".first", 0, state_count - 1)
            last_state = integer(raw["last"], item_path + ".last", 0, state_count - 1)
            if first_state == last_state or not isinstance(raw["repeat_start"], bool):
                fail(item_path, "animation bounds/repeat_start are malformed")
            flags = 1 if raw["repeat_start"] else 0
            rate = integer(raw["rate_bodies"], item_path + ".rate_bodies", 1, 65535)
        elif op_name == "jump":
            target = integer(raw["target_step"], item_path + ".target_step", 0, 65535)
        steps.append(Step(STEP_OP[op_name], flags, duration, first_state, last_state, rate, target))
    if not steps:
        fail(path, "program must have steps")
    for index, step in enumerate(steps):
        if step.op == STEP_OP["jump"] and step.target >= len(steps):
            fail(f"{path}[{index}].target_step", "target is outside the program")
    return tuple(steps), trigger


def build_level(
    name: str,
    dynamic: dict[str, Any],
    native_map: dict[str, Any],
    course_path: Path,
) -> Level:
    path = f"$.levels[{name}]"
    expected_bindings, expected_variants, expected_states, expected_words = EXPECTED_COUNTS[name]
    if dynamic.get("course_id") != native_map.get("course_id"):
        fail(path + ".course_id", "dynamic/native-map course IDs differ")
    course_id = integer(dynamic.get("course_id"), path + ".course_id", 1, 6)
    if dynamic.get("level") != (0 if name == "practice" else 1) or native_map.get("level") != dynamic.get("level"):
        fail(path + ".level", "unexpected or inconsistent level index")
    if native_map.get("mapping_hashes", {}).get("dynamic_bindings_sha256") != MAPPING_HASH[name]:
        fail(path + ".mapping_hashes", "dynamic binding digest is not pinned")

    try:
        course = compile_courses.parse_course(compile_courses.load_canonical_json(course_path))
    except compile_courses.CourseError as error:
        raise SidecarError(f"{course_path}: {error}") from error
    if course.symbol != f"arcade_preview_{name}" or course.course_id != course_id:
        fail(str(course_path), "preview symbol/course ID mismatch")
    if course.content_hash != COURSE_CONTENT_HASH[name] or course.schema_minor != 1:
        fail(str(course_path), "preview semantic identity/version mismatch")
    if len(course.patches) != 1 or course.patches[0].id != 0 or course.patches[0].cell_height_rows_q32 is None:
        fail(str(course_path), "preview must have one int32-corner patch 0")
    patch = course.patches[0]

    states_raw = sequence(dynamic.get("resolved_states"), path + ".resolved_states")
    if len(states_raw) != expected_states:
        fail(path + ".resolved_states", f"expected {expected_states} states")
    state_words: list[tuple[int, ...]] = []
    state_deltas: list[list[int]] = []
    for state_index, raw in enumerate(states_raw):
        state_path = f"{path}.resolved_states[{state_index}]"
        if not isinstance(raw, dict) or raw.get("state") != state_index:
            fail(state_path, "states must be dense and ordered")
        words = sequence(raw.get("words"), state_path + ".words")
        deltas = sequence(raw.get("binding_deltas_q"), state_path + ".binding_deltas_q")
        if len(words) != expected_words or len(deltas) != expected_bindings:
            fail(state_path, "word/delta vector length mismatch")
        state_words.append(tuple(integer(word, state_path + ".words", 0, 65535) for word in words))
        state_deltas.append([integer(delta, state_path + ".binding_deltas_q", -(1 << 31), (1 << 31) - 1) for delta in deltas])

    dynamic_bindings = sequence(dynamic.get("bindings"), path + ".bindings")
    map_bindings = sequence(native_map.get("dynamic_bindings"), path + ".dynamic_bindings")
    if len(dynamic_bindings) != expected_bindings or len(map_bindings) != expected_bindings:
        fail(path + ".bindings", f"expected {expected_bindings} bindings")
    startup = sequence(dynamic.get("startup_vectors"), path + ".startup_vectors")
    vector_sources: list[tuple[list[int], list[int]]] = [
        (list(words), deltas) for words, deltas in zip(state_words, state_deltas)
    ]
    for vector_index, raw in enumerate(startup):
        vector_path = f"{path}.startup_vectors[{vector_index}]"
        if not isinstance(raw, dict):
            fail(vector_path, "expected an object")
        words = sequence(raw.get("words"), vector_path + ".words")
        deltas = sequence(raw.get("binding_deltas_q"), vector_path + ".binding_deltas_q")
        if len(words) != expected_words or len(deltas) != expected_bindings:
            fail(vector_path, "word/delta vector length mismatch")
        vector_sources.append((
            [integer(word, vector_path + ".words", 0, 65535) for word in words],
            [integer(delta, vector_path + ".binding_deltas_q", -(1 << 31), (1 << 31) - 1) for delta in deltas],
        ))

    bindings: list[Binding] = []
    variants: list[Variant] = []
    targets: set[tuple[int, int, int]] = set()
    for index, (review, mapped) in enumerate(zip(dynamic_bindings, map_bindings)):
        item_path = f"{path}.bindings[{index}]"
        if not isinstance(review, dict) or not isinstance(mapped, dict) or mapped.get("binding_id") != index:
            fail(item_path, "binding order/shape mismatch")
        pairs = (
            ("a", "review_a"), ("b", "review_b"),
            ("word_index", "word_index"),
            ("native_corner_index", "corner_index"),
            ("decode_lane", "decode_lane"),
        )
        for review_key, map_key in pairs:
            if review.get(review_key) != mapped.get(map_key):
                fail(item_path, f"dynamic/native-map {review_key} mismatch")
        patch_id = integer(mapped.get("patch_id"), item_path + ".patch_id", 0, (1 << 32) - 1)
        cell_index = integer(mapped.get("cell_index"), item_path + ".cell_index", 0, patch.columns * patch.rows - 1)
        word_index = integer(mapped.get("word_index"), item_path + ".word_index", 0, expected_words - 1)
        corner = integer(mapped.get("corner_index"), item_path + ".corner_index", 0, 3)
        lane = integer(mapped.get("decode_lane"), item_path + ".decode_lane", 0, 3)
        a = integer(mapped.get("review_a"), item_path + ".review_a", 0, patch.columns - 1)
        b = integer(mapped.get("review_b"), item_path + ".review_b", 0, patch.rows - 1)
        if patch_id != 0 or cell_index != b * patch.columns + a:
            fail(item_path, "binding does not target the preview row-major cell")
        target = (patch_id, cell_index, corner)
        if target in targets:
            fail(item_path, "duplicate patch/cell/corner target")
        targets.add(target)
        if patch.cell_height_rows_q32[b][a][corner] != state_deltas[0][index]:
            fail(item_path, "preview frozen corner is not reviewed state 0")
        first_variant = len(variants)
        seen: dict[int, int] = {}
        for words, deltas in vector_sources:
            raw_word = words[word_index]
            delta = deltas[index]
            if raw_word in seen:
                if seen[raw_word] != delta:
                    fail(item_path, f"raw word {raw_word:#06x} has conflicting deltas")
                continue
            seen[raw_word] = delta
            variants.append(Variant(raw_word, delta))
        bindings.append(Binding(patch_id, cell_index, word_index, corner, lane, first_variant, len(variants) - first_variant))
    if len(variants) != expected_variants:
        fail(path + ".variants", f"expected {expected_variants}, derived {len(variants)}")

    activation_name = dynamic.get("activation")
    if activation_name not in ACTIVATION:
        fail(path + ".activation", "unsupported activation")
    owner = dynamic.get("owner")
    if not isinstance(owner, dict):
        fail(path + ".owner", "expected an object")
    window = sequence(owner.get("stream_window_min_max_inclusive"), path + ".owner.stream_window")
    if len(window) != 2:
        fail(path + ".owner.stream_window", "expected two bounds")
    stream_min = integer(window[0], path + ".owner.stream_window[0]", -32768, 32767)
    stream_max = integer(window[1], path + ".owner.stream_window[1]", stream_min, 32767)
    program_id = integer(owner.get("source_tag"), path + ".owner.source_tag", 0, (1 << 32) - 1)
    steps, trigger = parse_steps(dynamic.get("program_steps"), expected_states, path + ".program_steps")
    level = Level(
        name, f"native_course_arcade_preview_{name}_dynamic", course_id,
        course.content_hash, ACTIVATION[activation_name], program_id,
        stream_min, stream_max, *trigger, tuple(state_words), steps,
        tuple(bindings), tuple(variants),
    )
    identity = sidecar_hash(level)
    if identity != EXPECTED_IDENTITY[name]:
        fail(path + ".identity", f"derived {identity:#018x}, expected {EXPECTED_IDENTITY[name]:#018x}")
    return Level(**{**level.__dict__, "identity": identity})


def hash_unsigned(value: int, item: int, width: int) -> int:
    for shift in range(0, width * 8, 8):
        value = ((value ^ ((item >> shift) & 0xFF)) * FNV_PRIME) & U64_MASK
    return value


def sidecar_hash(level: Level) -> int:
    value = FNV_OFFSET
    for item, width in ((level.asset_hash, 8), (level.course_id, 4), (1, 2), (1, 2), (1, 8)):
        value = hash_unsigned(value, item, width)
    for item, width in (
        (level.program_id, 4), (level.activation, 2), (0, 2), (0, 2),
        (level.stream_min, 2), (level.stream_max, 2),
        (level.trigger_x, 2), (level.trigger_y, 2),
        (level.trigger_width, 2), (level.trigger_height, 2),
        (len(level.state_words), 8),
    ):
        value = hash_unsigned(value, item, width)
    for words in level.state_words:
        value = hash_unsigned(value, 1, 8)
        value = hash_unsigned(value, 0, 2)
        value = hash_unsigned(value, len(words), 2)
        for word in words:
            value = hash_unsigned(value, word, 2)
    value = hash_unsigned(value, len(level.steps), 8)
    for step in level.steps:
        for item, width in (
            (step.op, 1), (step.flags, 1), (step.duration, 2),
            (step.first_state, 2), (step.last_state, 2),
            (step.rate, 2), (step.target, 2),
        ):
            value = hash_unsigned(value, item, width)
    value = hash_unsigned(value, len(level.bindings), 8)
    for binding in level.bindings:
        for item, width in (
            (binding.patch_id, 4), (binding.cell_index, 4),
            (binding.word_index, 2), (binding.corner_index, 1),
            (binding.decode_lane, 1), (binding.variant_offset, 4),
            (binding.variant_count, 2),
        ):
            value = hash_unsigned(value, item, width)
    value = hash_unsigned(value, len(level.variants), 8)
    for variant in level.variants:
        value = hash_unsigned(value, variant.raw_word, 2)
        value = hash_unsigned(value, variant.delta_q, 4)
    return value


def generated_header(levels: tuple[Level, ...]) -> str:
    lines = [
        "/* Generated by tools/course_extract/compile_arcade_dynamic_sidecars.py; do not edit. */",
        "#ifndef MARBLE_GENERATED_NATIVE_COURSE_ARCADE_DYNAMIC_SIDECARS_H",
        "#define MARBLE_GENERATED_NATIVE_COURSE_ARCADE_DYNAMIC_SIDECARS_H",
        "",
        '#include "native_course_dynamic.h"',
        "",
    ]
    for level in levels:
        macro = level.name.upper()
        lines.extend((
            f"#define NATIVE_ARCADE_{macro}_DYNAMIC_IDENTITY UINT64_C(0x{level.identity:016x})",
            f"#define NATIVE_ARCADE_{macro}_DYNAMIC_BINDING_COUNT {len(level.bindings)}u",
            f"#define NATIVE_ARCADE_{macro}_DYNAMIC_VARIANT_COUNT {len(level.variants)}u",
            f"extern const NativeCourseDynamicSidecar {level.symbol};",
            "",
        ))
    lines.extend(("#endif", ""))
    return "\n".join(lines)


def generated_source(levels: tuple[Level, ...]) -> str:
    lines = [
        "/* Generated by tools/course_extract/compile_arcade_dynamic_sidecars.py; do not edit. */",
        '#include "native_course_arcade_dynamic_sidecars.h"',
        "",
        "#include <stddef.h>",
        "",
    ]
    for level in levels:
        prefix = level.symbol
        word_count = len(level.state_words[0])
        lines.append(f"static const uint16_t {prefix}_state_words[{len(level.state_words)}][{word_count}] = {{")
        for words in level.state_words:
            lines.append("    {" + ", ".join(f"UINT16_C(0x{word:04x})" for word in words) + "},")
        lines.extend(("};", "", f"static const NativeCourseDynamicWordSpan {prefix}_spans[] = {{"))
        for index in range(len(level.state_words)):
            lines.append(f"    {{.first_word = 0, .word_count = {word_count}, .words = {prefix}_state_words[{index}]}},")
        lines.extend(("};", "", f"static const NativeCourseDynamicStatePatch {prefix}_states[] = {{"))
        for index in range(len(level.state_words)):
            lines.append(f"    {{.spans = &{prefix}_spans[{index}], .span_count = 1}},")
        lines.extend(("};", "", f"static const NativeCourseDynamicStep {prefix}_steps[] = {{"))
        for step in level.steps:
            lines.append(
                "    {" + f".op = {step.op}, .flags = {step.flags}, .duration_bodies = {step.duration}, "
                f".first_state = {step.first_state}, .last_state = {step.last_state}, "
                f".rate_bodies = {step.rate}, .target_step = {step.target}" + "},"
            )
        lines.extend(("};", "", f"static const NativeCourseDynamicProgram {prefix}_programs[] = {{", "    {"))
        lines.extend((
            f"        .id = UINT32_C(0x{level.program_id:x}), .activation = {level.activation}, .initial_state = 0,",
            "        .flags = 0, .reserved = 0,",
            f"        .stream_min = {level.stream_min}, .stream_max = {level.stream_max},",
            f"        .trigger_x = {level.trigger_x}, .trigger_y = {level.trigger_y},",
            f"        .trigger_width = {level.trigger_width}, .trigger_height = {level.trigger_height},",
            f"        .states = {prefix}_states, .state_count = {len(level.state_words)},",
            f"        .steps = {prefix}_steps, .step_count = {len(level.steps)},",
            "    },", "};", "",
            f"static const NativeCourseDynamicCornerBinding {prefix}_bindings[] = {{",
        ))
        for binding in level.bindings:
            lines.append(
                "    {" + f".patch_id = {binding.patch_id}u, .cell_index = {binding.cell_index}u, "
                f".word_index = {binding.word_index}, .corner_index = {binding.corner_index}, "
                f".decode_lane = {binding.decode_lane}, .variant_offset = {binding.variant_offset}u, "
                f".variant_count = {binding.variant_count}, .reserved = 0" + "},"
            )
        lines.extend(("};", "", f"static const NativeCourseDynamicCornerVariant {prefix}_variants[] = {{"))
        for variant in level.variants:
            lines.append(f"    {{.raw_word = UINT16_C(0x{variant.raw_word:04x}), .reserved = 0, .delta_q = {variant.delta_q}}},")
        lines.extend(("};", "", f"const NativeCourseDynamicSidecar {prefix} = {{"))
        lines.extend((
            f"    .identity = UINT64_C(0x{level.identity:016x}),",
            f"    .asset_content_hash = UINT64_C(0x{level.asset_hash:016x}),",
            f"    .course_id = {level.course_id}u, .asset_version_major = 1, .asset_version_minor = 1,",
            f"    .programs = {prefix}_programs, .program_count = 1,",
            f"    .bindings = {prefix}_bindings, .binding_count = {len(level.bindings)},",
            f"    .variants = {prefix}_variants, .variant_count = {len(level.variants)},",
            "};", "",
        ))
    return "\n".join(lines)


def write_if_changed(path: Path, text: str) -> None:
    encoded = text.encode("utf-8")
    try:
        if path.read_bytes() == encoded:
            return
    except FileNotFoundError:
        pass
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_suffix(path.suffix + ".tmp")
    temporary.write_bytes(encoded)
    temporary.replace(path)


def compile_sidecars(
    dynamic_path: Path,
    native_map_path: Path,
    practice_course_path: Path,
    beginner_course_path: Path,
    out_dir: Path,
    check: bool = False,
) -> tuple[Path, Path, tuple[Level, ...]]:
    dynamic_document = load_pinned_json(dynamic_path, DYNAMIC_SHA256)
    map_document = load_pinned_json(native_map_path, NATIVE_MAP_SHA256)
    if dynamic_document.get("format") != "arcade-course-dynamic-sidecar-review-v3":
        fail("$.format", "unexpected dynamic review format")
    if map_document.get("format") != "arcade-course-native-cell-map-review-v1":
        fail("$.format", "unexpected native-map format")
    dynamic_levels = keyed_levels(dynamic_document, "dynamic")
    map_levels = keyed_levels(map_document, "native_map")
    courses = {"practice": practice_course_path, "beginner": beginner_course_path}
    for name, path in courses.items():
        raw = path.read_bytes()
        actual = hashlib.sha256(raw).hexdigest()
        if actual != COURSE_SHA256[name]:
            raise SidecarError(f"{path}: SHA-256 {actual} does not match pinned {COURSE_SHA256[name]}")
    levels = tuple(build_level(name, dynamic_levels[name], map_levels[name], courses[name]) for name in ("practice", "beginner"))
    header_path = out_dir / "native_course_arcade_dynamic_sidecars.h"
    source_path = out_dir / "native_course_arcade_dynamic_sidecars.c"
    outputs = ((header_path, generated_header(levels)), (source_path, generated_source(levels)))
    if check:
        stale = []
        for path, expected in outputs:
            try:
                actual = path.read_text(encoding="utf-8")
            except FileNotFoundError:
                stale.append(str(path))
            else:
                if actual != expected:
                    stale.append(str(path))
        if stale:
            raise SidecarError("generated output is missing or stale: " + ", ".join(stale))
    else:
        for path, output in outputs:
            write_if_changed(path, output)
    return source_path, header_path, levels


def argument_parser() -> argparse.ArgumentParser:
    review = ROOT / "data" / "courses" / "review"
    parser = argparse.ArgumentParser(description="compile pinned arcade dynamic sidecars")
    parser.add_argument("--dynamic", type=Path, default=review / "arcade_practice_beginner.dynamic.json")
    parser.add_argument("--native-map", type=Path, default=review / "arcade_practice_beginner.native-map.json")
    parser.add_argument("--practice-course", type=Path, required=True)
    parser.add_argument("--beginner-course", type=Path, required=True)
    parser.add_argument("--out-dir", type=Path, required=True)
    parser.add_argument("--check", action="store_true")
    return parser


def main(argv: Sequence[str] | None = None) -> int:
    args = argument_parser().parse_args(argv)
    try:
        source, header, levels = compile_sidecars(
            args.dynamic, args.native_map, args.practice_course,
            args.beginner_course, args.out_dir, args.check,
        )
    except (OSError, SidecarError) as error:
        print(f"arcade dynamic compiler: error: {error}", file=sys.stderr)
        return 1
    action = "checked" if args.check else "generated"
    identities = " ".join(f"{level.name}=0x{level.identity:016x}" for level in levels)
    print(f"{action} {source} {header} {identities}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
