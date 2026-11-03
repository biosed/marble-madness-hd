#!/usr/bin/env python3
"""ROM-free checks for promoted Practice/Beginner dynamic gameplay data."""

from __future__ import annotations

import hashlib
import json
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DATA = ROOT / "data" / "courses" / "review" / "arcade_practice_beginner.dynamic.json"
EXPECTED_SHA256 = "9dbe5af4f8abadd022309229b89d7693ca42544e966fedb810e5a78b8a7a9029"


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
            self.payload["format"], "arcade-course-dynamic-sidecar-review-v3"
        )
        self.assertEqual(
            self.payload["source"]["dynamic_owner_report_sha256"],
            "ed5e5fab09ee1eeb68cdafe38f5484601896fb0ec9557305ab4f115b6f2fb58c",
        )
        self.assertEqual(
            self.payload["source"]["dynamic_owner_semantic_sha256"],
            "d79b77acb7cb916a3c4727b140512fdaa989139c5056081cd8812b7faed51246",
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
        self.assertEqual(origins["practice"]["scroll_range_signed_word"], 360)
        self.assertEqual(origins["practice"]["scroll_max_signed_word"], -15784)
        self.assertEqual(origins["practice"]["max_stream_sector"], 22)
        self.assertEqual(origins["beginner"]["descriptor"], 0x2C54C)
        self.assertEqual(origins["beginner"]["scroll_origin_signed_word"], -16152)
        self.assertEqual(origins["beginner"]["scroll_range_signed_word"], 920)
        self.assertEqual(origins["beginner"]["scroll_max_signed_word"], -15232)
        self.assertEqual(origins["beginner"]["max_stream_sector"], 57)

        driver = stream["player_driver"]
        self.assertEqual(driver["player_array_ram"], 0x400018)
        self.assertEqual(driver["player_stride"], 0xE2)
        self.assertEqual(
            driver["eligibility"]["active_byte_offset_and_value"], [0x18, 1]
        )
        self.assertEqual(driver["eligibility"]["allowed_state_values"], [0, 1, 3, 4, 5])
        self.assertEqual(
            driver["eligibility"]["conditional_mode_byte_offset_and_value"],
            [0x36, 2],
        )
        self.assertEqual(
            driver["eligibility"]["conditional_mode_requires_positive_long_offset"],
            0x08,
        )
        self.assertEqual(driver["progress_word_offset"], 0x20)
        self.assertEqual(driver["cross_axis_word_offset"], 0x1E)
        self.assertEqual(driver["selected_value"], "signed word at player +0x20")
        self.assertEqual(
            driver["progress_formula"],
            "int16(scroll_axis + projected_z_high + 0x54 - "
            "asr32(sign_extend16(player_x_q19_high) + "
            "sign_extend16(player_y_q19_high), 1))",
        )
        self.assertEqual(
            driver["cross_axis_formula"],
            "int16(int16(player_y_q19_high) - int16(player_x_q19_high) + 0x88)",
        )
        self.assertEqual(driver["player_projection_writer_routine"], [0x1B9CC, 0x1BAB2])
        self.assertEqual(
            driver["player_projection_absolute_long_call_sites"],
            [0x12704, 0x15966, 0x15B4E, 0x2531E, 0x2599E, 0x25AB8],
        )
        self.assertEqual(driver["player_physics_projection_call"], 0x12704)
        self.assertEqual(
            driver["not_player_projection"]["absolute_long_call_sites"],
            [0x190B6, 0x19232],
        )
        self.assertEqual(
            driver["not_player_projection"]["callers_iterate_pool_at_ram"],
            0x401890,
        )
        self.assertEqual(
            driver["beginner_selection"], "minimum eligible player progress"
        )

        layout = driver["position_layout"]
        self.assertEqual(layout["player_x_q19_signed_long_offset"], 0x0C)
        self.assertEqual(layout["player_y_q19_signed_long_offset"], 0x10)
        self.assertEqual(layout["player_z_q16_signed_long_offset"], 0x14)
        self.assertEqual(
            layout["collision_cell_formula"],
            [
                "asr16(player_x_q19_high, 3)",
                "asr16(player_y_q19_high, 3)",
            ],
        )
        self.assertEqual(
            layout["collision_subcell_formula"],
            ["player_x_q19_high & 7", "player_y_q19_high & 7"],
        )
        self.assertEqual((-9 >> 3, -9 & 7), (-2, 7))
        self.assertEqual((-1 >> 3, -1 & 7), (-1, 7))

        projected_z = driver["projected_z_high"]
        self.assertEqual(projected_z["routine"], [0x1B9F8, 0x1BA34])
        self.assertEqual(projected_z["normal"], "int16(player_z_q16_high)")
        self.assertEqual(projected_z["special"], "int16(player_z_q16_high + 2)")
        self.assertTrue(projected_z["comparison_strict"])
        self.assertEqual(
            projected_z["special_only_if_all"],
            [
                "player byte +0x58 is one of 0x2F, 0x30, 0x31",
                "bit 0 of player_x_q19_high is set",
                "68k signed abs(player velocity-x long at +0) is greater than 0x4000",
            ],
        )

        controller = stream["controller"]
        self.assertEqual(
            controller["state_ram"],
            {
                "active_byte": 0x400008,
                "direction_signed_byte": 0x400004,
                "fallback_target_signed_word": 0x40000C,
                "phase_signed_word": 0x400000,
                "playfield_dirty_byte": 0x400006,
                "speed_signed_byte": 0x40000A,
                "submitted_frame_counter_long": 0x400010,
            },
        )
        cadence = controller["cadence"]
        self.assertEqual(cadence["ordinary_body_rate_hz"], 30)
        self.assertEqual(cadence["ordinary_body_controller_call"], 0x10FCE)
        self.assertEqual(cadence["counter_increment_instruction"], 0x287A6)
        self.assertEqual(
            cadence["idle_condition"],
            "run only when (submitted_frame_counter & 7) == 0",
        )
        self.assertIn("prior-body projection", cadence["projection_lag"])

        constants = controller["constants"]
        self.assertEqual(constants["step_magnitudes_raw_units"], [1, 2, 4])
        self.assertEqual(constants["low_dead_band"], 72)
        self.assertEqual(constants["high_dead_band"], 168)
        self.assertEqual(constants["inner_distance"], 16)
        self.assertEqual(constants["outer_distance"], 48)
        self.assertEqual(constants["phase_modulus"], 512)
        positive = controller["positive_axis"]
        negative = controller["negative_axis"]
        self.assertEqual(
            positive["enter_if"], "progress < 72 or (active and direction == +1)"
        )
        self.assertEqual(
            negative["enter_if"], "progress > 168 or (active and direction == -1)"
        )
        self.assertEqual(positive["speed_choice"][0], "progress < 24: speed = 4")
        self.assertEqual(negative["speed_choice"][0], "progress > 216: speed = 4")
        self.assertEqual(
            positive["stop_after_accepted_move_if"],
            "real progress > 88 and direction == +1",
        )
        self.assertEqual(
            negative["stop_after_accepted_move_if"],
            "real progress < 152 and direction == -1",
        )
        self.assertTrue(controller["commit"]["bounds_are_inclusive"])
        self.assertTrue(controller["commit"]["stream_before_axis_store"])

        crosscheck = stream["mame_semantic_crosscheck"]
        self.assertFalse(crosscheck["raw_ram_or_logs_tracked"])
        vectors = {vector["name"]: vector for vector in crosscheck["vectors"]}
        self.assertEqual(
            set(vectors),
            {"practice_normal_setup_player_1", "beginner_normal_setup_player_1"},
        )
        expected_vectors = {
            "practice_normal_setup_player_1": (140, 140, 16384, -16144, 184),
            "beginner_normal_setup_player_1": (220, 108, 16378, -16152, 146),
        }
        for name, (x_high, y_high, z_high, axis, expected) in expected_vectors.items():
            vector = vectors[name]
            computed = axis + z_high + 0x54 - ((x_high + y_high) >> 1)
            computed = ((computed + 0x8000) & 0xFFFF) - 0x8000
            self.assertEqual(vector["special_z_correction"], 0)
            self.assertEqual(vector["computed_progress_word"], computed)
            self.assertEqual(vector["observed_player_word_0x20"], expected)
            self.assertEqual(computed, expected)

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

    def test_stream_sector_crossings_and_inclusive_windows(self) -> None:
        def sector(raw_axis: int, origin: int) -> int:
            return (raw_axis - origin) >> 4

        practice_origin = -16144
        self.assertEqual(sector(-16169, practice_origin), -2)
        self.assertEqual(sector(-16144, practice_origin), 0)
        self.assertEqual(sector(-15936, practice_origin), 13)
        self.assertEqual(sector(-15921, practice_origin), 13)
        self.assertEqual(sector(-15920, practice_origin), 14)

        beginner_origin = -16152
        self.assertEqual(sector(-15945, beginner_origin), 12)
        self.assertEqual(sector(-15944, beginner_origin), 13)
        self.assertEqual(sector(-15512, beginner_origin), 40)
        self.assertEqual(sector(-15497, beginner_origin), 40)
        self.assertEqual(sector(-15496, beginner_origin), 41)

        beginner = self.levels["beginner"]
        low, high = beginner["owner"]["stream_window_min_max_inclusive"]
        self.assertEqual((low, high), (13, 40))
        self.assertFalse(low <= 12 <= high)
        self.assertTrue(low <= 13 <= high)
        self.assertTrue(low <= 40 <= high)
        self.assertFalse(low <= 41 <= high)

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
            [9680, 12998, 12482, 26064, 61510, 61506, 17872, 49862, 49346],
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
        self.assertEqual([binding["word_index"] for _, binding in spawn], [4, 5, 5, 4])
        p0 = [states[0]["binding_deltas_q"][i] // 8 + 0x4000 for i, _ in spawn]
        p5 = [states[5]["binding_deltas_q"][i] // 8 + 0x4000 for i, _ in spawn]
        self.assertEqual(p0, [16384, 16384, 16384, 16384])
        self.assertEqual(p5, [16390, 16386, 16386, 16390])

    def test_beginner_exact_cycle_and_startup_variants(self) -> None:
        beginner = self.levels["beginner"]
        states = beginner["resolved_states"]
        self.assertEqual(len(states), 7)
        self.assertEqual(
            states[0]["words"],
            [
                61384,
                61512,
                28616,
                61512,
                28616,
                61512,
                28616,
                39496,
                61512,
                39496,
                39496,
                39496,
            ],
        )
        self.assertEqual(
            states[6]["words"],
            [
                76,
                13784,
                28628,
                61524,
                28624,
                61520,
                28620,
                80,
                61516,
                39892,
                39760,
                39628,
            ],
        )
        self.assertEqual(beginner["owner"]["stream_window_min_max_inclusive"], [13, 40])
        self.assertNotIn("stream_window_min_inclusive_max_exclusive", beginner["owner"])
        steps = beginner["program_steps"]
        self.assertEqual([steps[i]["rate_bodies"] for i in (0, 2, 4)], [2, 2, 2])
        self.assertEqual(steps[1]["bodies"], 15)
        self.assertEqual(steps[3]["bodies"], 30)
        self.assertTrue(steps[2]["repeat_start"])
        self.assertTrue(steps[4]["repeat_start"])
        self.assertEqual(2 * 2 + 15 + 2 * 2 + 30 + 20, 73)

        startup = {vector["name"]: vector for vector in beginner["startup_vectors"]}
        self.assertEqual(set(startup), {"power_on_zero", "stale_practice_p0"})
        self.assertEqual(startup["power_on_zero"]["words"], [0] * 12)
        self.assertTrue(
            all(
                delta == -131072
                for delta in startup["power_on_zero"]["binding_deltas_q"]
            )
        )
        self.assertEqual(startup["stale_practice_p0"]["words"], [61504] * 9 + [0, 0, 0])

    def test_binding_raw_variants_are_consistent(self) -> None:
        for level in self.payload["levels"]:
            variants = {}
            for vector in [*level["resolved_states"], *level["startup_vectors"]]:
                for index, (binding, delta) in enumerate(
                    zip(level["bindings"], vector["binding_deltas_q"])
                ):
                    key = (index, vector["words"][binding["word_index"]])
                    previous = variants.setdefault(key, delta)
                    self.assertEqual(previous, delta)
            self.assertEqual(len(variants), level["summary"]["variant_count"])


if __name__ == "__main__":
    unittest.main()
