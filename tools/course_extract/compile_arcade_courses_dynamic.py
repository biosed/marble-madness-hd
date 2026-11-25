#!/usr/bin/env python3
"""Compile ROM-free arcade dynamic programs for Practice, Beginner, Ultimate."""

from __future__ import annotations

import argparse
import hashlib
import json
import sys
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import compile_courses  # noqa: E402

FNV_OFFSET = 14695981039346656037
FNV_PRIME = 1099511628211
U64_MASK = (1 << 64) - 1

ARCADE_TO_NATIVE_LANE = (1, 0, 3, 2)  # P00=1, P10=0, P11=3, P01=2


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
    slug: str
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


def program_spec(slug: str) -> tuple[int, int, int, int, tuple[int, int, int, int], tuple[Step, ...]]:
    # (activation, program_id, stream_min, stream_max, (tx, ty, tw, th), steps)
    if slug == "practice":
        return (
            2,  # NATIVE_COURSE_DYNAMIC_SETUP_STREAMED_OWNER
            17,
            0,
            13,
            (16, 16, 3, 3),
            (
                Step(0, 0, 150, 0, 0, 0, 0),
                Step(1, 0, 0, 0, 0, 0, 0),
                Step(2, 0, 0, 0, 5, 2, 0),
                Step(0, 0, 45, 0, 0, 0, 0),
                Step(2, 1, 0, 5, 0, 10, 0),
                Step(0, 0, 5, 0, 0, 0, 0),
                Step(4, 0, 0, 0, 0, 0, 0),
            ),
        )
    if slug == "beginner":
        return (
            1,  # NATIVE_COURSE_DYNAMIC_STREAMED_OWNER
            3,
            13,
            40,
            (0, 0, 0, 0),
            (
                Step(2, 0, 0, 0, 6, 2, 0),
                Step(0, 0, 15, 0, 0, 0, 0),
                Step(2, 1, 0, 6, 0, 2, 0),
                Step(0, 0, 30, 0, 0, 0, 0),
                Step(2, 1, 0, 0, 6, 2, 0),
                Step(3, 0, 0, 0, 0, 0, 1),
            ),
        )
    if slug == "ultimate":
        return (
            0,  # NATIVE_COURSE_DYNAMIC_SETUP_OWNER
            25,
            0,
            48,
            (0, 0, 0, 0),
            (
                Step(0, 0, 45, 0, 0, 0, 0),
                Step(2, 0, 0, 0, 3, 18, 0),
                Step(0, 0, 45, 0, 0, 0, 0),
                Step(2, 1, 0, 3, 0, 18, 0),
                Step(3, 0, 0, 0, 0, 0, 0),
            ),
        )
    raise ValueError(f"unsupported dynamic slug {slug}")


def build_level(entry: dict, course_path: Path) -> Level:
    slug = entry["slug"]
    course = compile_courses.parse_course(compile_courses.load_canonical_json(course_path))
    activation, program_id, smin, smax, trigger, steps = program_spec(slug)

    bindings: list[Binding] = []
    variants: list[Variant] = []
    for b, vlist in zip(entry["bindings"], entry["variants_by_binding"]):
        first = len(variants)
        for v in vlist:
            variants.append(Variant(v["raw_word"], v["delta_q"]))
        bindings.append(
            Binding(
                0,
                b["cell_index"],
                b["word_index"],
                b["corner_index"],
                b["decode_lane"],
                first,
                len(variants) - first,
            )
        )

    state_words = tuple(tuple(w) for w in entry["state_words"])
    lvl = Level(
        slug,
        f"native_course_arcade_{slug}_dynamic",
        entry["course_id"],
        course.content_hash,
        activation,
        program_id,
        smin,
        smax,
        trigger[0],
        trigger[1],
        trigger[2],
        trigger[3],
        state_words,
        steps,
        tuple(bindings),
        tuple(variants),
    )
    return Level(**{**lvl.__dict__, "identity": sidecar_hash(lvl)})


def generated_header(levels: tuple[Level, ...]) -> str:
    lines = [
        "/* Generated by tools/course_extract/compile_arcade_courses_dynamic.py; do not edit. */",
        "#ifndef MARBLE_GENERATED_NATIVE_COURSE_ARCADE_DYNAMIC_H",
        "#define MARBLE_GENERATED_NATIVE_COURSE_ARCADE_DYNAMIC_H",
        "",
        '#include "native_course_dynamic.h"',
        "",
    ]
    for level in levels:
        lines.append(f"extern const NativeCourseDynamicSidecar {level.symbol};")
    lines.extend(("", "#endif", ""))
    return "\n".join(lines)


def generated_source(levels: tuple[Level, ...]) -> str:
    lines = [
        "/* Generated by tools/course_extract/compile_arcade_courses_dynamic.py; do not edit. */",
        '#include "native_course_arcade_dynamic.h"',
        "",
        "#include <stddef.h>",
        "",
    ]
    for level in levels:
        prefix = level.symbol
        word_count = len(level.state_words[0])
        lines.append(f"static const uint16_t {prefix}_state_words[{len(level.state_words)}][{word_count}] = {{")
        for words in level.state_words:
            lines.append("    {" + ", ".join(f"UINT16_C(0x{w:04x})" for w in words) + "},")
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
    tmp = path.with_suffix(path.suffix + ".tmp")
    tmp.write_bytes(encoded)
    tmp.replace(path)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--arcade-dir", type=Path, default=ROOT / "data" / "courses" / "arcade")
    parser.add_argument("--out-dir", type=Path, required=True)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()

    dyn_doc = json.loads((args.arcade_dir / "arcade_dynamic_programs.json").read_text(encoding="utf-8"))
    levels = tuple(
        build_level(entry, args.arcade_dir / f"arcade_{entry['slug']}.course.json")
        for entry in dyn_doc["levels"]
    )
    header_path = args.out_dir / "native_course_arcade_dynamic.h"
    source_path = args.out_dir / "native_course_arcade_dynamic.c"
    outputs = ((header_path, generated_header(levels)), (source_path, generated_source(levels)))
    if args.check:
        for path, expected in outputs:
            if not path.is_file() or path.read_text(encoding="utf-8") != expected:
                raise SystemExit(f"stale or missing generated file: {path}")
    else:
        for path, text in outputs:
            write_if_changed(path, text)
    print(f"arcade dynamic sidecars: {', '.join(f'{l.slug}=0x{l.identity:016x}' for l in levels)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
