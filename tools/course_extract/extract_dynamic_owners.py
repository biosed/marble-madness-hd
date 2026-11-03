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


def i16(data: bytes, address: int) -> int:
    return struct.unpack_from(">h", data, address)[0]


def u32(data: bytes, address: int) -> int:
    return struct.unpack_from(">I", data, address)[0]


def absolute_jsr_call_sites(data: bytes, target: int) -> list[int]:
    """Return every aligned 68010 ``JSR absolute-long`` call to *target*."""
    opcode = b"\x4e\xb9" + struct.pack(">I", target)
    return [
        address
        for address in range(0, len(data) - len(opcode) + 1, 2)
        if data.startswith(opcode, address)
    ]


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
        records.append(
            {
                "render_record": p,
                "graphics_record": graphics,
                "terrain_patch": terrain,
                "destination_word": destination,
                "word_count": count,
                "words": words,
                "terrain_patch_component": component(
                    data, terrain, terrain + 4 + 2 * count
                ),
            }
        )
        p += 8
        if len(records) > 64:
            raise ValueError(f"unterminated render sequence at 0x{address:X}")
    return {
        "address": address,
        "records": records,
        "component": component(data, address, end),
    }


def dynamic_cells(
    decoder, image, level_index: int, states: list[list[int]]
) -> dict[str, Any]:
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
            direct_occurrences[index].append(
                {
                    "vertex": list(level.rc_to_vertex(r, c)),
                    "scan": [r, c],
                    "encoded_code": code,
                }
            )
    affected = []
    for a, b, _r, _c in decoder.cell_domain(level):
        bindings = list(level.quad_dynamic_word_indices(a, b))
        if any(index is not None for index in bindings):
            affected.append(
                {
                    "cell": [a, b],
                    "corner_order": ["P00", "P10", "P11", "P01"],
                    "dynamic_word_by_corner": bindings,
                }
            )

    resolved_states = []
    for state_index, words in enumerate(states):
        decoder.set_dynamic_words(image, level, words, f"ROM_state_{state_index}")
        resolved_states.append(
            {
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
            }
        )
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
    actual = data[address : address + len(expected)]
    if actual != expected:
        raise ValueError(
            f"instruction mismatch at 0x{address:X}: {actual.hex()} != {expected.hex()}"
        )


def assert_component_sha(
    data: bytes, address: int, length: int, expected_sha256: str
) -> None:
    actual = sha(data[address : address + length])
    if actual != expected_sha256:
        raise ValueError(
            f"component mismatch at 0x{address:X}: {actual} != {expected_sha256}"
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

    # Fail closed on the exact stream-coordinate, inclusive-bound, setup, and
    # body-order instructions.  These checks keep the semantic description
    # below tied to this verified program image rather than to disassembly
    # notes or a native-camera approximation.
    stream_component_checks = {
        0x10428: (
            46,
            "adec8bd315c37f95820339ff8e5aefd7314f91d6963c75247d6742a80e39517b",
        ),
        0x1052A: (
            78,
            "4d60fda7560e1dfd470252fe5309b7cc23e2337db0fb296b79f9b94b2130542b",
        ),
        0x12DFE: (
            8,
            "4c10419f24167f740fc40bc33ae4f87ea71bdbd269c02c8c6a32f9d0bc37fdd5",
        ),
        0x12E30: (
            26,
            "dc8d6d20a9e995cd48f58688ad74088a7020a53ddaf975bc51eb080376c18354",
        ),
        0x12E7E: (
            18,
            "fe644e9f8d115f9f2c1225a10e79c0c9f60f74f108e3b54402682be34881c666",
        ),
        0x12EBC: (
            18,
            "fe644e9f8d115f9f2c1225a10e79c0c9f60f74f108e3b54402682be34881c666",
        ),
        0x12EF6: (
            42,
            "c1a6f723f4c5472f5f125f42d9e7d105e8a46691fc5cc0b3368ea6f7115ab708",
        ),
        0x1411C: (
            50,
            "d61d6c45ada0eb9b2cb41f30a7aa0278f0b39fc01217be42ee343dd4be5d4be6",
        ),
        0x1414E: (
            150,
            "10be0db822a76e8fa2989d02b6a1348440a8177d4e75e70b6707f3b8807eb5eb",
        ),
        0x14448: (
            46,
            "d87522b1ffcd30a07491d99ae966cacdf51845158611d3be213cc9e7a1a14bbd",
        ),
        0x144E8: (
            50,
            "83ba5c46a7ae4d73fcc2f8f1de123ca62d8544652e39077f71620f83ef8017b0",
        ),
        0x1451A: (
            94,
            "4ae96b7c51d7462ee926fddedf65b9fbf90904efcaa8725a8f29c1a2881e0a12",
        ),
        0x16ED6: (
            18,
            "52d72b16415bd0cdf98c057788ac6f3c28583a5c3a2e5e9a692a9227fc7e67e2",
        ),
        0x16F32: (
            52,
            "75e5f02d34ebddc881965961f08217766a5c2ef55e8441a1ddc3cae39e5c457e",
        ),
        0x12704: (
            6,
            "1d1e758bdd3261979eefb80c2a5612790e8e73c54544924177d234ceb26e56e5",
        ),
        0x1B9CC: (
            230,
            "9ae01b74e3ed144303d1a2a7800259544ddf04f7b2527d5a4b5d891684942b3c",
        ),
        0x199D6: (
            104,
            "bb3d9a3ed01e08e35552d3df859c390f3ec0eda172f88c736a9df79246b6dbad",
        ),
        0x1F1CA: (
            14,
            "c76067281f2dbceb9281347b39f8ceaaf8ba297d67a3fca05aacbfdec2657f85",
        ),
        0x105C4: (
            86,
            "348418fd11f77222db3e75aa2d23bd2ab9485abfa2428ac67d531a6149a24e05",
        ),
        0x10FCE: (
            66,
            "296f74f989abd203c4c39cb4ea3f934c8507ec013d1f2f565a7f8066494deb55",
        ),
        0x110D2: (
            18,
            "403720ab6b434b855345a3097ca3a0da669c0ce591363f72d689ba42248c53a4",
        ),
        0x11374: (
            18,
            "2bb03bc7021e48fee11ca63d7bd910e8ad120bb60080ebecfdf2cd542779c38f",
        ),
        0x11A1A: (
            18,
            "12681105b65cc6c3b70e0e0ccc40e11ed37ebf88d6c04730fb268702e4816e40",
        ),
        0x113C6: (
            8,
            "c19bbef5a713cf4b5f68ba0265fcdf1b0f311fd8f1cf69fc0b106bd621b9e725",
        ),
        0x11544: (
            30,
            "4c85373460f73b3176ecec5a77e814346f20c7d02c215d03bd576af08864e4a0",
        ),
    }
    for address, (length, expected) in stream_component_checks.items():
        assert_component_sha(data, address, length, expected)

    player_projection_calls = absolute_jsr_call_sites(data, 0x1B9CC)
    if player_projection_calls != [
        0x12704,
        0x15966,
        0x15B4E,
        0x2531E,
        0x2599E,
        0x25AB8,
    ]:
        raise ValueError(
            f"unexpected FUN_1B9CC absolute-long callers {player_projection_calls}"
        )
    pooled_projection_calls = absolute_jsr_call_sites(data, 0x199D6)
    if pooled_projection_calls != [0x190B6, 0x19232]:
        raise ValueError(
            f"unexpected FUN_199D6 absolute-long callers {pooled_projection_calls}"
        )

    level_origins = []
    for name, level_index in (("practice", 0), ("beginner", 1)):
        descriptor = u32(data, 0x2BE00 + 4 * level_index)
        origin = i16(data, descriptor + 0x10)
        axis_range = i16(data, descriptor + 0x12)
        level_origins.append(
            {
                "descriptor": descriptor,
                "level": level_index,
                "name": name,
                "scroll_origin_signed_word": origin,
                "scroll_range_signed_word": axis_range,
                "scroll_max_signed_word": origin + axis_range,
                "max_stream_sector": axis_range >> 4,
            }
        )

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
        "format": "marble-practice-beginner-dynamic-owner-evidence-v3",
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
        "stream_position": {
            "compared_value": {
                "name": "new_stream_sector",
                "object_streamer_register": "signed byte d3",
                "old_value_register": "signed byte d2",
                "owner_bounds": "signed bytes at owner-list offsets 0 and 1",
                "routine": [0x12DFA, 0x12F42],
            },
            "derivation": {
                "routine": [0x144E4, 0x14648],
                "scroll_axis_ram_long": 0x40097C,
                "scroll_axis_runtime_word": 0x40097E,
                "scroll_axis_storage": (
                    "sign-extended signed 16-bit playfield/camera axis in a long"
                ),
                "level_descriptor_pointer_ram": 0x400474,
                "level_origin_signed_word_offset": 0x10,
                "formula": (
                    "int8(asr32(sign_extend16(scroll_axis) - "
                    "sign_extend16(level_descriptor.word_0x10), 4))"
                ),
                "raw_axis_units_per_sector": 16,
                "rounding": "arithmetic shift: floor toward negative infinity",
                "result_storage": "low byte, interpreted as signed for bounds",
                "level_origins": level_origins,
            },
            "player_driver": {
                "player_array_ram": 0x400018,
                "player_stride": 0xE2,
                "eligibility": {
                    "active_byte_offset_and_value": [0x18, 1],
                    "allowed_state_byte_offset": 0x1A,
                    "allowed_state_values": [0, 1, 3, 4, 5],
                    "conditional_mode_byte_offset_and_value": [0x36, 2],
                    "conditional_mode_requires_positive_long_offset": 0x08,
                },
                "position_layout": {
                    "velocity_x_signed_long_offset": 0,
                    "player_x_q19_signed_long_offset": 0x0C,
                    "player_y_q19_signed_long_offset": 0x10,
                    "player_z_q16_signed_long_offset": 0x14,
                    "x_high_units_per_collision_cell": 8,
                    "y_high_units_per_collision_cell": 8,
                    "collision_cell_formula": [
                        "asr16(player_x_q19_high, 3)",
                        "asr16(player_y_q19_high, 3)",
                    ],
                    "collision_subcell_formula": [
                        "player_x_q19_high & 7",
                        "player_y_q19_high & 7",
                    ],
                    "cell_rounding": "signed arithmetic shift: floor toward negative infinity",
                },
                "projection_history_base_offset": 0x1E,
                "cross_axis_word_offset": 0x1E,
                "cross_axis_formula": (
                    "int16(int16(player_y_q19_high) - int16(player_x_q19_high) + 0x88)"
                ),
                "progress_word_offset": 0x20,
                "selected_value": "signed word at player +0x20",
                "progress_formula": (
                    "int16(scroll_axis + projected_z_high + 0x54 - "
                    "asr32(sign_extend16(player_x_q19_high) + "
                    "sign_extend16(player_y_q19_high), 1))"
                ),
                "projected_z_high": {
                    "normal": "int16(player_z_q16_high)",
                    "special": "int16(player_z_q16_high + 2)",
                    "special_only_if_all": [
                        "player byte +0x58 is one of 0x2F, 0x30, 0x31",
                        "bit 0 of player_x_q19_high is set",
                        "68k signed abs(player velocity-x long at +0) is greater than 0x4000",
                    ],
                    "comparison_strict": True,
                    "routine": [0x1B9F8, 0x1BA34],
                },
                "projection_history": (
                    "FUN_1B9CC packs cross-axis at +0x1E and progress at +0x20; "
                    "if the packed long differs from both prior entries it shifts "
                    "two history longs and writes the new current long"
                ),
                "selection": (
                    "minimum eligible player progress on levels other than 4; "
                    "maximum on level 4"
                ),
                "beginner_selection": "minimum eligible player progress",
                "player_projection_writer_routine": [0x1B9CC, 0x1BAB2],
                "player_projection_absolute_long_call_sites": player_projection_calls,
                "player_physics_projection_call": 0x12704,
                "not_player_projection": {
                    "routine": [0x199D6, 0x19A3E],
                    "absolute_long_call_sites": pooled_projection_calls,
                    "callers_iterate_pool_at_ram": 0x401890,
                    "reason": (
                        "this similar routine packs cross-axis at object +0x20; "
                        "it is not the writer of player +0x20"
                    ),
                },
                "scroll_controller_routine": [0x13EE6, 0x144E4],
            },
            "controller": {
                "state_ram": {
                    "phase_signed_word": 0x400000,
                    "direction_signed_byte": 0x400004,
                    "playfield_dirty_byte": 0x400006,
                    "active_byte": 0x400008,
                    "speed_signed_byte": 0x40000A,
                    "fallback_target_signed_word": 0x40000C,
                    "submitted_frame_counter_long": 0x400010,
                },
                "cadence": {
                    "ordinary_body_rate_hz": 30,
                    "ordinary_body_controller_call": 0x10FCE,
                    "idle_condition": (
                        "run only when (submitted_frame_counter & 7) == 0"
                    ),
                    "active_condition": "run on every ordinary body",
                    "gate_routine": [0x1411C, 0x14132],
                    "counter_increment_instruction": 0x287A6,
                    "projection_lag": (
                        "the controller reads player +0x20 before the current "
                        "ordinary body's player-physics projection call, so it "
                        "consumes the stored prior-body projection"
                    ),
                },
                "constants": {
                    "low_dead_band": 72,
                    "high_dead_band": 168,
                    "inner_distance": 16,
                    "outer_distance": 48,
                    "step_magnitudes_raw_units": [1, 2, 4],
                    "phase_modulus": 512,
                    "rom_table": [0x1F1CA, 0x1F1D8],
                },
                "positive_axis": {
                    "enter_if": "progress < 72 or (active and direction == +1)",
                    "speed_choice": [
                        "progress < 24: speed = 4",
                        "else progress < 56: speed = 2",
                        "else progress > 72: speed = 1",
                        "else retain speed",
                    ],
                    "candidate": (
                        "phase = (phase + speed) mod 512; "
                        "axis = int16(axis + sign_extend8(speed))"
                    ),
                    "reject_if": "signed axis > descriptor.word_0x10 + descriptor.word_0x12",
                    "stop_after_accepted_move_if": "real progress > 88 and direction == +1",
                },
                "negative_axis": {
                    "enter_if": "progress > 168 or (active and direction == -1)",
                    "speed_choice": [
                        "progress > 216: speed = 4",
                        "else progress > 184: speed = 2",
                        "else progress < 168: speed = 1",
                        "else retain speed",
                    ],
                    "candidate": (
                        "phase = (phase - speed) mod 512; "
                        "axis = int16(axis - sign_extend8(speed))"
                    ),
                    "reject_if": "signed axis < descriptor.word_0x10",
                    "stop_after_accepted_move_if": "real progress < 152 and direction == -1",
                },
                "no_eligible_player": {
                    "inactive": "return without movement",
                    "active_existing_target": "use fallback_target as synthetic progress",
                    "active_new_target": [
                        "speed == 4: +direction target 24, -direction target 216",
                        "speed == 2: +direction target 56, -direction target 184",
                        "otherwise: +direction target 72, -direction target 168",
                    ],
                    "target_update_after_move": (
                        "int16(target + speed) for +direction; "
                        "int16(target - speed) for -direction"
                    ),
                },
                "commit": {
                    "stream_before_axis_store": True,
                    "playfield_dirty_if": "asr16(old_phase,3) != asr16(new_phase,3)",
                    "bounds_are_inclusive": True,
                    "rejected_bound_move": (
                        "clear active and restore old phase/axis; do not partially clamp"
                    ),
                    "signed_wrap": (
                        "progress, phase candidates, axis and fallback target use "
                        "68010 word arithmetic; reachable Practice/Beginner axes "
                        "remain inside int16 range"
                    ),
                },
            },
            "mame_semantic_crosscheck": {
                "raw_ram_or_logs_tracked": False,
                "vectors": [
                    {
                        "name": "practice_normal_setup_player_1",
                        "level": 0,
                        "player_x_q19_high": 140,
                        "player_y_q19_high": 140,
                        "player_z_q16_high": 16384,
                        "scroll_axis": -16144,
                        "special_z_correction": 0,
                        "computed_progress_word": 184,
                        "observed_player_word_0x20": 184,
                    },
                    {
                        "name": "beginner_normal_setup_player_1",
                        "level": 1,
                        "player_x_q19_high": 220,
                        "player_y_q19_high": 108,
                        "player_z_q16_high": 16378,
                        "scroll_axis": -16152,
                        "special_z_correction": 0,
                        "computed_progress_word": 146,
                        "observed_player_word_0x20": 146,
                    },
                ],
                "result": "both normal MAME RAM vectors exactly match FUN_1B9CC",
            },
            "window_semantics": {
                "interval": "inclusive_min_and_max",
                "spawn": (
                    "new sector equals either bound and old sector is outside "
                    "the inclusive interval"
                ),
                "delete": ("old sector equals a bound and new sector crosses outward"),
                "active_owner_bound_word_offsets": [0x52, 0x54],
            },
            "timing": {
                "ordinary_body": {
                    "routine": [0x10FCE, 0x11020],
                    "prior_patch_drain": 0x13F00,
                    "stream_call": 0x14460,
                    "owner_update": 0x1100A,
                    "effect": (
                        "drain the prior patch, stream/spawn/delete, then update "
                        "objects; a newly queued patch is copied at the next "
                        "ordinary body's prior-patch drain"
                    ),
                },
                "stage_setup": {
                    "synthetic_stream_calls": [0x105DC, 0x105F8],
                    "owner_update": 0x10600,
                    "same_setup_patch_drain": 0x10614,
                },
            },
            "setup_restart_advance": {
                "axis_initializer": [0x16EC6, 0x16F6A],
                "non_level_4_axis": "descriptor.word_0x10",
                "non_level_4_synthetic_old_axis_delta": -25,
                "practice_beginner_setup_sectors_old_new": [-2, 0],
                "practice_setup_result": (
                    "cross lower bound 0 and spawn/update/drain owner in setup"
                ),
                "beginner_setup_result": (
                    "does not cross inclusive [13,40]; owner remains absent"
                ),
                "object_slots_cleared_by_setup": True,
                "dynamic_word_table_cleared_by_setup": False,
                "full_setup_callers": [
                    {
                        "axis_initializer_call": 0x110D8,
                        "setup_call": 0x110DE,
                    },
                    {
                        "axis_initializer_call_inside_advance": 0x11A26,
                        "setup_call": 0x113C6,
                    },
                    {
                        "axis_initializer_call": 0x1154A,
                        "setup_call": 0x1155C,
                    },
                ],
                "advance_level_increment": 0x1137A,
                "advance_reinitialize_inside_routine": 0x11A26,
                "advance_setup_call": 0x113C6,
                "effect": (
                    "every proved full-stage setup entry, including course "
                    "advance and new-race/re-entry setup, resets the axis to "
                    "sector 0 and clears owners/queues, but preserves the last "
                    "copied dynamic words until a later owner patch overwrites them"
                ),
            },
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
            "physical_ownership": dynamic_cells(decoder, image, 0, practice_states),
        },
        "beginner": {
            "level": 1,
            "owner": beginner_owner,
            "owner_script_component": component(data, 0x1DB12, 0x1DB4A),
            "forward_sequence": beginner_forward,
            "reverse_sequence": beginner_reverse,
            "program": [
                (
                    "inclusive stream window [13,40], spawn mode=2 tag=0x03 "
                    "at (61,56,0x3F88)"
                ),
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
            "physical_ownership": dynamic_cells(decoder, image, 1, beginner_states),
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
                "The exact cabinet-flow label for full-setup caller 0x1155C is "
                "left unnamed; its axis reinitialization and setup behavior are "
                "proved independently."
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
