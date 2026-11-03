#!/usr/bin/env python3
"""ROM-free checks for promoted Practice/Beginner dynamic gameplay data."""

from __future__ import annotations

import hashlib
import json
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DATA = ROOT / "data" / "courses" / "review" / "arcade_practice_beginner.dynamic.json"
EXPECTED_SHA256 = "8bea408a0d6d549b600de98a68545f77948bdd90a2a905a8438e3b7c66ca9f61"


class DynamicGameplayDataTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        raw = DATA.read_bytes()
        cls.payload = json.loads(raw)
        cls.sha256 = hashlib.sha256(raw).hexdigest()
        cls.levels = {level["name"]: level for level in cls.payload["levels"]}

    def test_provenance_and_global_lifecycle(self) -> None:
        self.assertEqual(self.sha256, EXPECTED_SHA256)
        self.assertEqual(
            self.payload["format"], "arcade-course-dynamic-sidecar-review-v2"
        )
        self.assertEqual(
            self.payload["source"]["dynamic_owner_report_sha256"],
            "a0f4b7f67a8ed0f19d1199854c5376905dfb34f03d7fd9ff2c250c9942e10d33",
        )
        self.assertEqual(
            self.payload["source"]["dynamic_owner_semantic_sha256"],
            "442289c30e38b2f21cf7fe7899cc04f4cccb9fe2e7e6835f2da3649a2aa7fd0d",
        )
        runtime = self.payload["global_runtime"]
        self.assertEqual(runtime["word_count"], 112)
        self.assertEqual(runtime["ticks_per_object_body"], 4)
        self.assertFalse(runtime["race_setup_clears_words"])
        self.assertEqual(
            runtime["write_order"],
            "drain_previous_patch_then_stream_and_owner_update_queue_for_next_body",
        )
        self.assertTrue(self.payload["production"]["arcade_stream_position_proved"])
        self.assertFalse(self.payload["production"]["native_stream_position_wired"])
        self.assertFalse(self.payload["production"]["native_level_wired"])

    def test_stream_position_is_exact_arcade_camera_sector(self) -> None:
        stream = self.payload["global_runtime"]["stream_position"]
        compared = stream["compared_value"]
        self.assertEqual(compared["name"], "new_stream_sector")
        self.assertEqual(compared["object_streamer_register"], "signed byte d3")

        derivation = stream["derivation"]
        self.assertEqual(derivation["scroll_axis_ram_long"], 0x40097C)
        self.assertEqual(derivation["scroll_axis_runtime_word"], 0x40097E)
        self.assertEqual(derivation["level_origin_signed_word_offset"], 0x10)
        self.assertEqual(derivation["raw_axis_units_per_sector"], 16)
        self.assertEqual(
            derivation["rounding"],
            "arithmetic shift: floor toward negative infinity",
        )
        self.assertEqual(
            derivation["formula"],
            "int8(asr32(sign_extend16(scroll_axis) - "
            "sign_extend16(level_descriptor.word_0x10), 4))",
        )
        origins = {entry["name"]: entry for entry in derivation["level_origins"]}
        self.assertEqual(origins["practice"]["descriptor"], 0x2BEE2)
        self.assertEqual(origins["practice"]["scroll_origin_signed_word"], -16144)
        self.assertEqual(origins["beginner"]["descriptor"], 0x2C54C)
        self.assertEqual(origins["beginner"]["scroll_origin_signed_word"], -16152)

        driver = stream["player_driver"]
        self.assertEqual(driver["player_array_ram"], 0x400018)
        self.assertEqual(driver["player_stride"], 0xE2)
        self.assertEqual(
            driver["eligibility"]["active_byte_offset_and_value"], [0x18, 1]
        )
        self.assertEqual(
            driver["eligibility"]["allowed_state_values"], [0, 1, 3, 4, 5]
        )
        self.assertEqual(driver["packed_field_offset"], 0x20)
        self.assertEqual(driver["selected_half"], "signed high word")
        self.assertEqual(driver["controller_dead_band"], [72, 168])
        self.assertEqual(driver["axis_step_magnitudes_raw_units"], [1, 2, 4])
        self.assertFalse(driver["stream_driver_uses_packed_low_word"])
        self.assertEqual(
            driver["beginner_selection"], "minimum eligible player progress"
        )

        window = stream["window_semantics"]
        self.assertEqual(window["interval"], "inclusive_min_and_max")
        self.assertEqual(window["active_owner_bound_word_offsets"], [0x52, 0x54])
        setup = stream["setup_restart_advance"]
        self.assertEqual(setup["practice_beginner_setup_sectors_old_new"], [-2, 0])
        self.assertTrue(setup["object_slots_cleared_by_setup"])
        self.assertFalse(setup["dynamic_word_table_cleared_by_setup"])
        self.assertEqual(setup["advance_level_increment"], 0x1137A)
        self.assertEqual(setup["advance_reinitialize_inside_routine"], 0x11A26)
        self.assertEqual(
            setup["full_setup_callers"],
            [
                {"axis_initializer_call": 0x110D8, "setup_call": 0x110DE},
                {
                    "axis_initializer_call_inside_advance": 0x11A26,
                    "setup_call": 0x113C6,
                },
                {"axis_initializer_call": 0x1154A, "setup_call": 0x1155C},
            ],
        )

        timing = stream["timing"]
        self.assertEqual(timing["ordinary_body"]["prior_patch_drain"], 0x13F00)
        self.assertEqual(timing["ordinary_body"]["stream_call"], 0x14460)
        self.assertEqual(timing["ordinary_body"]["owner_update"], 0x1100A)
        self.assertEqual(timing["stage_setup"]["same_setup_patch_drain"], 0x10614)

    def test_exact_fanout_and_corner_order(self) -> None:
        expected = {"practice": (20, 48), "beginner": (30, 80)}
        native_map = (0, 1, 3, 2)
        lane_map = (1, 0, 3, 2)
        for name, (cells, bindings) in expected.items():
            level = self.levels[name]
            self.assertEqual(level["summary"]["affected_cells"], cells)
            self.assertEqual(level["summary"]["binding_count"], bindings)
            self.assertEqual(len(level["bindings"]), bindings)
            seen = set()
            for binding in level["bindings"]:
                evidence = binding["evidence_corner_index"]
                self.assertEqual(binding["native_corner_index"], native_map[evidence])
                self.assertEqual(binding["decode_lane"], lane_map[evidence])
                key = (binding["a"], binding["b"], binding["native_corner_index"])
                self.assertNotIn(key, seen)
                seen.add(key)
            for vector in [*level["resolved_states"], *level["startup_vectors"]]:
                self.assertEqual(len(vector["binding_deltas_q"]), bindings)

    def test_practice_exact_words_and_spawn_support(self) -> None:
        practice = self.levels["practice"]
        states = practice["resolved_states"]
        self.assertEqual(len(states), 6)
        self.assertEqual(states[0]["words"], [61504] * 9)
        self.assertEqual(
            states[5]["words"],
            [9680,12998,12482,26064,61510,61506,17872,49862,49346],
        )
        steps = practice["program_steps"]
        self.assertEqual(steps[0], {"op": "hold", "bodies": 150})
        self.assertEqual(steps[1]["rect"], [16, 16, 3, 3])
        self.assertEqual(steps[1]["players"], "either")
        self.assertEqual(steps[2]["rate_bodies"], 2)
        self.assertEqual(steps[3]["bodies"], 45)
        self.assertEqual(steps[4]["rate_bodies"], 10)
        self.assertTrue(steps[4]["repeat_start"])
        self.assertEqual(steps[5]["bodies"], 5)
        self.assertEqual(steps[6]["op"], "delete_freeze")

        spawn = [
            (i, binding)
            for i, binding in enumerate(practice["bindings"])
            if (binding["a"], binding["b"]) == (17, 17)
        ]
        spawn.sort(key=lambda pair: pair[1]["evidence_corner_index"])
        self.assertEqual([binding["word_index"] for _, binding in spawn], [4,5,5,4])
        p0 = [states[0]["binding_deltas_q"][i] // 8 + 0x4000 for i, _ in spawn]
        p5 = [states[5]["binding_deltas_q"][i] // 8 + 0x4000 for i, _ in spawn]
        self.assertEqual(p0, [16384,16384,16384,16384])
        self.assertEqual(p5, [16390,16386,16386,16390])

    def test_beginner_exact_cycle_and_startup_variants(self) -> None:
        beginner = self.levels["beginner"]
        states = beginner["resolved_states"]
        self.assertEqual(len(states), 7)
        self.assertEqual(states[0]["words"],
                         [61384,61512,28616,61512,28616,61512,
                          28616,39496,61512,39496,39496,39496])
        self.assertEqual(states[6]["words"],
                         [76,13784,28628,61524,28624,61520,
                          28620,80,61516,39892,39760,39628])
        self.assertEqual(
            beginner["owner"]["stream_window_min_max_inclusive"], [13, 40]
        )
        self.assertNotIn(
            "stream_window_min_inclusive_max_exclusive", beginner["owner"]
        )
        steps = beginner["program_steps"]
        self.assertEqual([steps[i]["rate_bodies"] for i in (0,2,4)], [2,2,2])
        self.assertEqual(steps[1]["bodies"], 15)
        self.assertEqual(steps[3]["bodies"], 30)
        self.assertTrue(steps[2]["repeat_start"])
        self.assertTrue(steps[4]["repeat_start"])
        self.assertEqual(2 * 2 + 15 + 2 * 2 + 30 + 20, 73)

        startup = {vector["name"]: vector for vector in beginner["startup_vectors"]}
        self.assertEqual(set(startup), {"power_on_zero", "stale_practice_p0"})
        self.assertEqual(startup["power_on_zero"]["words"], [0] * 12)
        self.assertTrue(all(
            delta == -131072
            for delta in startup["power_on_zero"]["binding_deltas_q"]
        ))
        self.assertEqual(
            startup["stale_practice_p0"]["words"], [61504] * 9 + [0,0,0]
        )

    def test_binding_raw_variants_are_consistent(self) -> None:
        for level in self.payload["levels"]:
            variants = {}
            for vector in [*level["resolved_states"], *level["startup_vectors"]]:
                for index, (binding, delta) in enumerate(zip(
                    level["bindings"], vector["binding_deltas_q"]
                )):
                    key = (index, vector["words"][binding["word_index"]])
                    previous = variants.setdefault(key, delta)
                    self.assertEqual(previous, delta)
            self.assertEqual(len(variants), level["summary"]["variant_count"])


if __name__ == "__main__":
    unittest.main()
