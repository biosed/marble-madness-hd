#!/usr/bin/env python3
"""Extract Practice/Beginner runtime terrain owners from a local CPU image.

This is ignored evidence tooling.  Its JSON output contains decoded semantic
codes, physical heights, addresses, and hashes; it never embeds the ROM image,
RAM dumps, screenshots, or MAME logs.
"""

from __future__ import annotations

import argparse
import hashlib
import importlib.util
import json
import struct
import sys
import zipfile
from pathlib import Path
from typing import Any


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
DECODER = ROOT / "tools" / "course_extract" / "arcade_terrain.py"
EXPECTED_IMAGE_SHA256 = (
    "847381b14a38d02170187ff21b63c0604915cd6416c694546d716a132b8c0684"
)
EXPECTED_TTL_BIOS_SHA256 = (
    "f83bd56dda7f9b60ac0917c2a9a9d6d33325496c55be3efffc83c7dcc91ee55f"
)


def sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def canonical(value: Any) -> bytes:
    return json.dumps(value, sort_keys=True, separators=(",", ":")).encode("ascii")


def load_decoder():
    spec = importlib.util.spec_from_file_location("pb_arcade_terrain", DECODER)
    if spec is None or spec.loader is None:
        raise RuntimeError(f"cannot import {DECODER}")
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module
    spec.loader.exec_module(module)
    return module


def u16(data: bytes, address: int) -> int:
    return struct.unpack_from(">H", data, address)[0]


def u32(data: bytes, address: int) -> int:
    return struct.unpack_from(">I", data, address)[0]


def component(data: bytes, start: int, end: int) -> dict[str, Any]:
    return {
        "start": start,
        "end_exclusive": end,
        "bytes": end - start,
        "sha256": sha(data[start:end]),
    }


def render_sequence(data: bytes, address: int) -> dict[str, Any]:
    """Read eight-byte render records through their FFFFFFFF sentinel."""
    records = []
    p = address
    while True:
        graphics = u32(data, p)
        if graphics == 0xFFFFFFFF:
            end = p + 4
            break
        terrain = u32(data, p + 4)
        destination = u16(data, terrain)
        count = u16(data, terrain + 2)
        words = [u16(data, terrain + 4 + 2 * i) for i in range(count)]
        records.append({
            "render_record": p,
            "graphics_record": graphics,
            "terrain_patch": terrain,
            "destination_word": destination,
            "word_count": count,
            "words": words,
            "terrain_patch_component": component(
                data, terrain, terrain + 4 + 2 * count
            ),
        })
        p += 8
        if len(records) > 64:
            raise ValueError(f"unterminated render sequence at 0x{address:X}")
    return {
        "address": address,
        "records": records,
        "component": component(data, address, end),
    }


def dynamic_cells(decoder, image, level_index: int, states: list[list[int]]) -> dict[str, Any]:
    level = decoder.build_level(image, level_index)
    referenced = decoder.referenced_dynamic_word_indices(level)
    direct_occurrences: dict[int, list[dict[str, Any]]] = {
        index: [] for index in referenced
    }
    for r, row in enumerate(level.codes):
        for c, code in enumerate(row):
            if not 0x800 <= code < 0x1000:
                continue
            index = (code & 0x7FE) // 2
            if index not in direct_occurrences:
                raise ValueError(
                    f"dynamic word {index} occurs directly but is not referenced"
                )
            direct_occurrences[index].append({
                "vertex": list(level.rc_to_vertex(r, c)),
                "scan": [r, c],
                "encoded_code": code,
            })
    affected = []
    for a, b, _r, _c in decoder.cell_domain(level):
        bindings = list(level.quad_dynamic_word_indices(a, b))
        if any(index is not None for index in bindings):
            affected.append({
                "cell": [a, b],
                "corner_order": ["P00", "P10", "P11", "P01"],
                "dynamic_word_by_corner": bindings,
            })

    resolved_states = []
    for state_index, words in enumerate(states):
        decoder.set_dynamic_words(image, level, words, f"ROM_state_{state_index}")
        resolved_states.append({
            "state": state_index,
            "words": words,
            "cells": [
                {
                    "cell": entry["cell"],
                    "physical_corners_P00_P10_P11_P01": list(
                        level.quad(*entry["cell"])
                    ),
                }
                for entry in affected
            ],
        })
    return {
        "referenced_words": referenced,
        "direct_vertex_occurrences_by_word": {
            str(index): direct_occurrences[index] for index in referenced
        },
        "affected_cell_count": len(affected),
        "affected_cells": affected,
        "states": resolved_states,
    }


def assert_bytes(data: bytes, address: int, expected_hex: str) -> None:
    expected = bytes.fromhex(expected_hex)
    actual = data[address:address + len(expected)]
    if actual != expected:
        raise ValueError(
            f"instruction mismatch at 0x{address:X}: {actual.hex()} != {expected.hex()}"
        )


def load_ttl_bios(path: Path) -> bytes:
    with zipfile.ZipFile(path) as archive:
        even = archive.read("136032.205.l13")
        odd = archive.read("136032.206.l12")
    if len(even) != len(odd):
        raise ValueError("Atari System 1 TTL BIOS halves differ in length")
    result = bytearray(2 * len(even))
    result[0::2] = even
    result[1::2] = odd
    bios = bytes(result)
    if sha(bios) != EXPECTED_TTL_BIOS_SHA256:
        raise ValueError(f"unexpected assembled TTL BIOS hash {sha(bios)}")
    return bios


def build_report(decoder, image, data: bytes, bios: bytes | None) -> dict[str, Any]:
    # Every direct absolute-long reference to $40076E in executable ROM below
    # $30000.  The two sampler references are reads; the other three paths can
    # write.  Only the generic render-patch copy owns Practice/Beginner.
    instruction_checks = {
        0x11AC2: "207c0040076e",  # L3 66-word baseline destination
        0x13628: "06810040076e",  # generic render-patch destination
        0x17890: "d3fc0040076e",  # terrain-height read
        0x1CBC4: "41f90040076e",  # main terrain sampler read
        0x1D0BC: "06800040076e",  # L3 travelling-wave destination
    }
    for address, expected in instruction_checks.items():
        assert_bytes(data, address, expected)

    practice_forward = render_sequence(data, 0x16658)
    practice_reverse = render_sequence(data, 0x1668C)
    beginner_forward = render_sequence(data, 0x21156)
    beginner_reverse = render_sequence(data, 0x21192)

    practice_states = [record["words"] for record in practice_forward["records"]]
    beginner_states = [record["words"] for record in beginner_forward["records"]]
    if [record["words"] for record in practice_reverse["records"]] != list(
        reversed(practice_states)
    ):
        raise ValueError("Practice reverse sequence is not exact state reversal")
    if [record["words"] for record in beginner_reverse["records"]] != list(
        reversed(beginner_states)
    ):
        raise ValueError("Beginner reverse sequence is not exact state reversal")

    practice_objects = decoder.level_objects(image, 0)
    beginner_objects = decoder.level_objects(image, 1)
    practice_owner = next(o for o in practice_objects if o["script"] == 0x1DE9E)
    beginner_owner = next(o for o in beginner_objects if o["script"] == 0x1DB12)

    report = {
        "format": "marble-practice-beginner-dynamic-owner-evidence-v1",
        "source": {
            "assembled_program_sha256": sha(data),
            "tracked_decoder_sha256": sha(DECODER.read_bytes()),
        },
        "absolute_table_references": [
            {
                "instruction": address,
                "role": role,
            }
            for address, role in (
                (0x11AC2, "Intermediate-only 66-word baseline copy; not L0/L1"),
                (0x13628, "generic visible render-record terrain patch copy"),
                (0x17890, "terrain code read"),
                (0x1CBC4, "terrain sampler read"),
                (0x1D0BC, "Intermediate travelling-wave writer; not L0/L1"),
            )
        ],
        "generic_patch_copy": {
            "routine": [0x1344C, 0x1365C],
            "patch_copy": [0x13610, 0x13642],
            "render_record_terrain_pointer_offset": 4,
            "patch_layout": ["destination_word", "word_count", "word_data..."],
            "destination": "0x40076E + 2*destination_word",
            "copy_instruction": 0x13636,
            "queue_clear_instruction": 0x13642,
        },
        "stage_and_body_lifecycle": {
            "full_stage_setup": {
                "routine": [0x10504, 0x10FCE],
                "known_callers": [0x110DE, 0x113C6, 0x1155C],
                "clear_tag6_owner_count": 0x10530,
                "clear_render_queue": [0x10564, 0x10572],
                "intermediate_only_level2_baseline_call": 0x105BE,
                "object_stream_calls": [0x105DC, 0x105F8],
                "object_update_call": 0x10600,
                "patch_queue_drain_call": 0x10614,
                "practice_beginner_baseline_rule": (
                    "none: only level 2 calls the 66-word ROM baseline copy"
                ),
            },
            "ordinary_body": {
                "routine": [0x10FCE, 0x11020],
                "render_and_previous_patch_queue_call": 0x10FCE,
                "generic_patch_drain_inside_render": 0x13F00,
                "object_update_and_next_patch_queue_call": 0x1100A,
                "ordering": (
                    "drain the prior queued render patch, then update all object "
                    "slots and queue the next render record"
                ),
            },
            "delete_or_stream_out": {
                "routine": [0x12F44, 0x12FD0],
                "table_write": False,
                "effect": (
                    "clear object state and its pending render queue entry; leave "
                    "the last copied dynamic words frozen until another owner copy"
                ),
            },
        },
        "practice": {
            "level": 0,
            "owner": practice_owner,
            "owner_script_component": component(data, 0x1DE9E, 0x1DEC0),
            "trigger_script_component": component(data, 0x1DE7C, 0x1DE9E),
            "forward_sequence": practice_forward,
            "reverse_sequence": practice_reverse,
            "program": [
                "spawn mode=1 tag=0x11 at (16,16,0)",
                "hold state 0 for opcode-3 count 150 object bodies",
                "opcode-8 checks live player in [x,x+3) x [y,y+3)",
                "inside: jump to 0x1DE7C; outside: opcode-15 delete",
                "0x1DE7C: forward states 0..5, rate 2 bodies, one pass",
                "hold state 5 for 45 bodies",
                "reverse states 5..0, rate 10 bodies, one pass",
                "hold state 0 for 5 bodies, then opcode-15 delete",
            ],
            "timing_in_object_bodies": {
                "pre_trigger_hold": 150,
                "forward_animation_rate": 2,
                "state_5_hold": 45,
                "reverse_animation_rate": 10,
                "final_state_0_hold": 5,
                "loop": False,
            },
            "physical_ownership": dynamic_cells(
                decoder, image, 0, practice_states
            ),
        },
        "beginner": {
            "level": 1,
            "owner": beginner_owner,
            "owner_script_component": component(data, 0x1DB12, 0x1DB4A),
            "forward_sequence": beginner_forward,
            "reverse_sequence": beginner_reverse,
            "program": [
                "stream window [13,40], spawn mode=2 tag=0x03 at (61,56,0x3F88)",
                "opcode-4 count 0 establishes an infinite loop at 0x1DB22",
                "forward states 0..6, rate 2 bodies, one pass",
                "hold state 6 for 15 bodies",
                "reverse states 6..0, rate 2 bodies, one pass",
                "hold state 0 for 30 bodies",
                "opcode-5 with zero counter jumps to 0x1DB22 forever",
            ],
            "timing_in_object_bodies": {
                "forward_animation_rate": 2,
                "state_6_hold": 15,
                "reverse_animation_rate": 2,
                "state_0_hold": 30,
                "full_cycle": 73,
                "loop": True,
            },
            "physical_ownership": dynamic_cells(
                decoder, image, 1, beginner_states
            ),
        },
        "lifecycle_code": {
            "object_stream_spawn_delete": [0x12DFA, 0x12F42],
            "object_delete": [0x12F44, 0x12FCE],
            "object_bytecode_interpreter": [0x12896, 0x12D44],
            "per_body_object_update": [0x13068, 0x132DE],
            "animation_advance_and_sentinel": [0x132E0, 0x13332],
            "render_record_queue": [0x13334, 0x1344A],
            "generic_render_and_patch_copy": [0x1344C, 0x1365A],
        },
        "unproved_or_deliberately_not_named": [
            (
                "The visual nouns 'gate' and 'platform' are not encoded by the ROM "
                "program; the evidence proves tag-03/tag-11 mutable-terrain owners."
            ),
            (
                "The exact cabinet-flow meaning of full-setup caller 0x1155C was not "
                "needed to prove table ownership and is left unnamed."
            ),
            (
                "No raw MAME logs exist in the reference directory; candidate "
                "dynamic_default arrays are corroboration only, never authority."
            ),
            (
                "No pause/time-up path has been claimed to clear these words; the "
                "proved resets are BIOS power-on clear, full-stage queue reset, and "
                "owner restart/overwrite behavior."
            ),
        ],
    }
    if bios is not None:
        # Power-on diagnostics first exercise a generic word fill at $084E;
        # the ordinary BIOS handoff then explicitly clears all game RAM at
        # $06E2..$06F6.  MAME's write tap reports the post-write PCs $0856
        # and $06F4 respectively for dynamic-table writes.
        assert_bytes(bios, 0x084E, "41e9fffe54883080b1ca65f8")
        assert_bytes(
            bios,
            0x06E2,
            "4ff900401f00303c1ffe41f900400000425855406cfa",
        )
        report["source"]["assembled_ttl_bios_sha256"] = sha(bios)
        report["power_on_ram_initialization"] = {
            "bios_generic_word_fill": {
                "routine": [0x084E, 0x085C],
                "write_instruction": 0x0854,
                "mame_write_tap_post_write_pc": 0x0856,
                "component": component(bios, 0x084E, 0x085C),
            },
            "bios_full_game_ram_clear": {
                "routine": [0x06E2, 0x06F8],
                "range_inclusive": [0x400000, 0x401FFE],
                "write_instruction": 0x06F2,
                "mame_write_tap_post_write_pc": 0x06F4,
                "component": component(bios, 0x06E2, 0x06F8),
            },
            "scope": "power-on/BIOS handoff, not a per-race dynamic initializer",
        }
    return report


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--image", required=True, type=Path)
    parser.add_argument(
        "--bios-zip",
        type=Path,
        help="optional local atarisy1.zip for power-on RAM-clear proof",
    )
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()

    data = args.image.read_bytes()
    actual = sha(data)
    if actual != EXPECTED_IMAGE_SHA256:
        raise SystemExit(
            f"assembled image hash {actual}; expected {EXPECTED_IMAGE_SHA256}"
        )
    decoder = load_decoder()
    image = decoder.Image(args.image)
    bios = load_ttl_bios(args.bios_zip) if args.bios_zip else None
    report = build_report(decoder, image, data, bios)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(report, indent=2, sort_keys=True) + "\n", "ascii")
    print(f"report_sha256={sha(args.out.read_bytes())}")
    print(f"semantic_sha256={sha(canonical(report))}")
    print(
        "practice_states=%d practice_cells=%d beginner_states=%d beginner_cells=%d"
        % (
            len(report["practice"]["forward_sequence"]["records"]),
            report["practice"]["physical_ownership"]["affected_cell_count"],
            len(report["beginner"]["forward_sequence"]["records"]),
            report["beginner"]["physical_ownership"]["affected_cell_count"],
        )
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
