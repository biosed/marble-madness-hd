CC ?= cc
CPPFLAGS += $(shell pkg-config --cflags sdl3) -Isrc
CFLAGS ?= -O2 -g
CFLAGS += -std=c11 -Wall -Wextra -Wpedantic -Werror -ffp-contract=off
LDFLAGS += -Wl,-rpath,'$$ORIGIN/lib'
LDLIBS += $(shell pkg-config --libs sdl3) -lm

BUILD := build
DIST_ROOT ?= $(CURDIR)/dist/marble-hd-$(shell uname -m)
DIST_ARCHIVE ?= $(DIST_ROOT).tar.gz
COURSE_FIXTURE_JSON := data/courses/fixtures/course_v1_fixture.json
COURSE_GENERATED_DIR := $(BUILD)/generated
COURSE_FIXTURE_C := $(COURSE_GENERATED_DIR)/native_course_fixture.c
COURSE_FIXTURE_H := $(COURSE_GENERATED_DIR)/native_course_fixture.h
ARCADE_PREVIEW_REVIEW_DIR := $(BUILD)/review/arcade_preview
ARCADE_PREVIEW_GENERATED_DIR := $(BUILD)/generated/arcade_preview
ARCADE_PREVIEW_PRACTICE_JSON := $(ARCADE_PREVIEW_REVIEW_DIR)/arcade_preview_practice.course.json
ARCADE_PREVIEW_BEGINNER_JSON := $(ARCADE_PREVIEW_REVIEW_DIR)/arcade_preview_beginner.course.json
ARCADE_PREVIEW_MANIFEST := $(ARCADE_PREVIEW_REVIEW_DIR)/arcade_preview_manifest.json
ARCADE_PREVIEW_PRACTICE_C := $(ARCADE_PREVIEW_GENERATED_DIR)/native_course_arcade_preview_practice.c
ARCADE_PREVIEW_PRACTICE_H := $(ARCADE_PREVIEW_GENERATED_DIR)/native_course_arcade_preview_practice.h
ARCADE_PREVIEW_BEGINNER_C := $(ARCADE_PREVIEW_GENERATED_DIR)/native_course_arcade_preview_beginner.c
ARCADE_PREVIEW_BEGINNER_H := $(ARCADE_PREVIEW_GENERATED_DIR)/native_course_arcade_preview_beginner.h
ARCADE_DYNAMIC_C := $(ARCADE_PREVIEW_GENERATED_DIR)/native_course_arcade_dynamic_sidecars.c
ARCADE_DYNAMIC_H := $(ARCADE_PREVIEW_GENERATED_DIR)/native_course_arcade_dynamic_sidecars.h
ARCADE_DYNAMIC_OBJECT := $(BUILD)/native_course_arcade_dynamic_sidecars.o
ARCADE_RUNTIME_DATA_OBJECTS := $(BUILD)/native_arcade_progress.o \
	$(BUILD)/native_arcade_respawn.o \
	$(BUILD)/native_arcade_dispatch_tables_data.o
NATIVE_OBJECTS := $(BUILD)/native_main.o $(BUILD)/native_game.o $(BUILD)/native_render.o \
	$(BUILD)/audio.o $(BUILD)/audio_engine.o \
	$(BUILD)/levels.o $(BUILD)/levels_beginner_intermediate.o \
	$(BUILD)/levels_aerial_silly.o $(BUILD)/levels_ultimate.o \
	$(BUILD)/levels_arcade_preview.o \
	$(BUILD)/native_course_arcade_preview_practice.o \
	$(BUILD)/native_course_arcade_preview_beginner.o \
	$(ARCADE_DYNAMIC_OBJECT) \
	$(BUILD)/native_course.o $(BUILD)/native_course_dynamic.o \
	$(BUILD)/arcade_physics.o $(ARCADE_RUNTIME_DATA_OBJECTS)
AUDIO_SMOKE_OBJECTS := $(BUILD)/audio_smoke_test.o $(BUILD)/audio.o \
	$(BUILD)/audio_engine.o $(BUILD)/native_game.o $(BUILD)/native_course.o \
	$(BUILD)/native_course_dynamic.o $(BUILD)/arcade_physics.o
AUDIO_ENGINE_TEST_OBJECTS := $(BUILD)/audio_engine_test.o $(BUILD)/audio_engine.o
NATIVE_GAME_TEST_OBJECTS := $(BUILD)/native_game_test.o $(BUILD)/native_game.o \
	$(BUILD)/levels.o $(BUILD)/levels_beginner_intermediate.o \
	$(BUILD)/levels_aerial_silly.o $(BUILD)/levels_ultimate.o \
	$(BUILD)/native_course.o $(BUILD)/native_course_dynamic.o \
	$(BUILD)/arcade_physics.o
NATIVE_COURSE_TEST_OBJECTS := $(BUILD)/native_course_test.o \
	$(BUILD)/native_course.o $(BUILD)/native_course_fixture.o
NATIVE_COURSE_DYNAMIC_TEST_OBJECTS := $(BUILD)/native_course_dynamic_test.o \
	$(BUILD)/native_course_dynamic.o $(BUILD)/native_course.o
ARCADE_PHYSICS_TEST_OBJECTS := $(BUILD)/arcade_physics_test.o \
	$(BUILD)/arcade_physics.o
NATIVE_ARCADE_STREAM_TEST_OBJECTS := $(BUILD)/native_arcade_stream_test.o \
	$(BUILD)/native_arcade_stream.o $(BUILD)/native_course_dynamic.o \
	$(BUILD)/native_course.o
NATIVE_ARCADE_RESPAWN_TEST_OBJECTS := $(BUILD)/native_arcade_respawn_test.o \
	$(BUILD)/native_arcade_respawn.o
NATIVE_ARCADE_OCCUPANCY_TEST_OBJECTS := $(BUILD)/native_arcade_occupancy_test.o \
	$(BUILD)/native_arcade_occupancy.o $(BUILD)/native_arcade_respawn.o
NATIVE_ARCADE_PROGRESS_TEST_OBJECTS := $(BUILD)/native_arcade_progress_test.o \
	$(BUILD)/native_arcade_progress.o
NATIVE_ARCADE_ACTORS_TEST_OBJECTS := $(BUILD)/native_arcade_actors_test.o \
	$(BUILD)/native_arcade_actors.o $(BUILD)/arcade_physics.o
NATIVE_ARCADE_PRESENTATION_TEST_OBJECTS := \
	$(BUILD)/native_arcade_presentation_test.o \
	$(BUILD)/native_arcade_presentation.o \
	$(BUILD)/native_arcade_actors.o $(BUILD)/arcade_physics.o
NATIVE_ARCADE_EVENT_JOURNAL_TEST_OBJECTS := \
	$(BUILD)/native_arcade_event_journal_test.o \
	$(BUILD)/native_arcade_event_journal.o
NATIVE_ARCADE_EVENT_ROUTER_TEST_OBJECTS := \
	$(BUILD)/native_arcade_event_router_test.o \
	$(BUILD)/native_arcade_event_router.o \
	$(BUILD)/native_arcade_event_journal.o
NATIVE_ARCADE_BARRIER_TEST_OBJECTS := \
	$(BUILD)/native_arcade_barrier_test.o \
	$(BUILD)/native_arcade_barrier.o \
	$(BUILD)/native_course_dynamic.o \
	$(BUILD)/native_course_arcade_preview_practice.o \
	$(BUILD)/native_course_arcade_preview_beginner.o \
	$(ARCADE_DYNAMIC_OBJECT) $(BUILD)/native_course.o
NATIVE_ARCADE_DISPATCH_TEST_OBJECTS := $(BUILD)/native_arcade_dispatch_test.o \
	$(BUILD)/native_arcade_dispatch.o $(BUILD)/native_arcade_actors.o \
	$(BUILD)/arcade_physics.o
NATIVE_ARCADE_PLAYER_LIFECYCLE_TEST_OBJECTS := \
	$(BUILD)/native_arcade_player_lifecycle_test.o \
	$(BUILD)/native_arcade_player_lifecycle.o \
	$(BUILD)/arcade_physics.o
NATIVE_ARCADE_PLAYER_PLACEMENT_TEST_OBJECTS := \
	$(BUILD)/native_arcade_player_placement_test.o \
	$(BUILD)/native_arcade_player_placement.o \
	$(BUILD)/native_arcade_player_lifecycle.o \
	$(BUILD)/native_arcade_occupancy.o \
	$(BUILD)/native_arcade_runtime.o \
	$(BUILD)/native_arcade_stream.o \
	$(BUILD)/native_arcade_dispatch_tables.o \
	$(BUILD)/native_arcade_actors.o \
	$(BUILD)/native_arcade_respawn.o \
	$(BUILD)/native_arcade_progress.o \
	$(BUILD)/native_course_dynamic.o \
	$(BUILD)/arcade_physics.o \
	$(BUILD)/levels_arcade_preview.o \
	$(BUILD)/native_course_arcade_preview_practice.o \
	$(BUILD)/native_course_arcade_preview_beginner.o \
	$(ARCADE_DYNAMIC_OBJECT) $(BUILD)/native_course.o \
	$(ARCADE_RUNTIME_DATA_OBJECTS)
NATIVE_ARCADE_PLAYER_LAYER_NOOP_TEST_OBJECTS := \
	$(BUILD)/native_arcade_player_layer_noop_test.o \
	$(BUILD)/native_arcade_player_layer_noop.o \
	$(BUILD)/native_arcade_player_placement.o \
	$(BUILD)/native_arcade_player_lifecycle.o \
	$(BUILD)/native_arcade_occupancy.o \
	$(BUILD)/native_arcade_runtime.o \
	$(BUILD)/native_arcade_stream.o \
	$(BUILD)/native_arcade_dispatch_tables.o \
	$(BUILD)/native_arcade_actors.o \
	$(BUILD)/native_arcade_respawn.o \
	$(BUILD)/native_arcade_progress.o \
	$(BUILD)/native_course_dynamic.o \
	$(BUILD)/arcade_physics.o \
	$(BUILD)/levels_arcade_preview.o \
	$(BUILD)/native_course_arcade_preview_practice.o \
	$(BUILD)/native_course_arcade_preview_beginner.o \
	$(ARCADE_DYNAMIC_OBJECT) $(BUILD)/native_course.o \
	$(ARCADE_RUNTIME_DATA_OBJECTS)
NATIVE_ARCADE_LATER_LAYER_TEST_OBJECTS := \
	$(BUILD)/native_arcade_later_layer_test.o \
	$(BUILD)/native_arcade_later_layer.o
NATIVE_ARCADE_SILLY_BONUS_POOL_TEST_OBJECTS := \
	$(BUILD)/native_arcade_silly_bonus_pool_test.o \
	$(BUILD)/native_arcade_silly_bonus_pool.o
NATIVE_ARCADE_LATER_TABLES_TEST_OBJECTS := \
	$(BUILD)/native_arcade_later_tables_test.o \
	$(BUILD)/native_arcade_later_tables.o \
	$(BUILD)/native_arcade_respawn.o \
	$(BUILD)/native_arcade_progress.o
NATIVE_ARCADE_SILLY_TYPE0F_POOL_TEST_OBJECTS := \
	$(BUILD)/native_arcade_silly_type0f_pool_test.o \
	$(BUILD)/native_arcade_silly_type0f_pool.o
NATIVE_ARCADE_DISPATCH_TABLES_TEST_OBJECTS := \
	$(BUILD)/native_arcade_dispatch_tables_test.o \
	$(BUILD)/native_arcade_dispatch_tables.o \
	$(BUILD)/native_arcade_dispatch_tables_data.o
NATIVE_ARCADE_TRANSACTION_CONTRACT_TEST_OBJECTS := \
	$(BUILD)/native_arcade_transaction_contract_test.o \
	$(BUILD)/native_arcade_occupancy.o \
	$(BUILD)/native_arcade_dispatch.o \
	$(BUILD)/native_arcade_dispatch_tables.o \
	$(BUILD)/native_arcade_runtime.o \
	$(BUILD)/native_arcade_stream.o \
	$(BUILD)/native_arcade_actors.o \
	$(BUILD)/native_course_dynamic.o \
	$(BUILD)/arcade_physics.o \
	$(BUILD)/levels_arcade_preview.o \
	$(BUILD)/native_course_arcade_preview_practice.o \
	$(BUILD)/native_course_arcade_preview_beginner.o \
	$(ARCADE_DYNAMIC_OBJECT) $(BUILD)/native_course.o \
	$(ARCADE_RUNTIME_DATA_OBJECTS)
NATIVE_ARCADE_RUNTIME_TEST_OBJECTS := $(BUILD)/native_arcade_runtime_test.o \
	$(BUILD)/native_arcade_stream.o $(BUILD)/native_arcade_actors.o \
	$(BUILD)/native_course_dynamic.o $(BUILD)/arcade_physics.o \
	$(ARCADE_RUNTIME_DATA_OBJECTS) \
	$(BUILD)/levels_arcade_preview.o \
	$(BUILD)/native_course_arcade_preview_practice.o \
	$(BUILD)/native_course_arcade_preview_beginner.o \
	$(ARCADE_DYNAMIC_OBJECT) $(BUILD)/native_course.o
NATIVE_ARCADE_RUNTIME_BINDING_TEST_OBJECTS := \
	$(BUILD)/native_arcade_runtime_binding_test.o \
	$(BUILD)/native_arcade_runtime.o $(BUILD)/native_arcade_stream.o \
	$(BUILD)/native_arcade_dispatch_tables.o \
	$(BUILD)/native_arcade_actors.o $(BUILD)/native_course_dynamic.o \
	$(BUILD)/arcade_physics.o $(ARCADE_RUNTIME_DATA_OBJECTS) \
	$(BUILD)/levels_arcade_preview.o \
	$(BUILD)/native_course_arcade_preview_practice.o \
	$(BUILD)/native_course_arcade_preview_beginner.o \
	$(ARCADE_DYNAMIC_OBJECT) $(BUILD)/native_course.o
NATIVE_ARCADE_PLAYER_BODY_TRANSACTION_TEST_OBJECTS := \
	$(BUILD)/native_arcade_player_body_transaction_test.o \
	$(BUILD)/native_arcade_player_body_sampler_whitebox.o \
	$(BUILD)/native_arcade_player_body_transaction.o \
	$(BUILD)/native_arcade_barrier.o \
	$(BUILD)/native_arcade_runtime.o $(BUILD)/native_arcade_stream.o \
	$(BUILD)/native_arcade_dispatch_tables.o \
	$(BUILD)/native_arcade_actors.o $(BUILD)/native_course_dynamic.o \
	$(BUILD)/arcade_physics.o $(ARCADE_RUNTIME_DATA_OBJECTS) \
	$(BUILD)/levels_arcade_preview.o \
	$(BUILD)/native_course_arcade_preview_practice.o \
	$(BUILD)/native_course_arcade_preview_beginner.o \
	$(ARCADE_DYNAMIC_OBJECT) $(BUILD)/native_course.o
NATIVE_ARCADE_CONTACT_PLAN_TEST_OBJECTS := \
	$(BUILD)/native_arcade_contact_plan_test.o \
	$(BUILD)/native_arcade_contact_plan.o \
	$(BUILD)/native_arcade_player_body_transaction.o \
	$(BUILD)/native_arcade_barrier.o \
	$(BUILD)/native_arcade_player_lifecycle.o \
	$(BUILD)/native_arcade_event_journal.o \
	$(BUILD)/native_arcade_runtime.o $(BUILD)/native_arcade_stream.o \
	$(BUILD)/native_arcade_dispatch_tables.o \
	$(BUILD)/native_arcade_actors.o $(BUILD)/native_course_dynamic.o \
	$(BUILD)/arcade_physics.o $(ARCADE_RUNTIME_DATA_OBJECTS) \
	$(BUILD)/levels_arcade_preview.o \
	$(BUILD)/native_course_arcade_preview_practice.o \
	$(BUILD)/native_course_arcade_preview_beginner.o \
	$(ARCADE_DYNAMIC_OBJECT) $(BUILD)/native_course.o
ARCADE_PREVIEW_LEVEL_TEST_OBJECTS := $(BUILD)/levels_arcade_preview_test.o \
	$(BUILD)/levels_arcade_preview.o \
	$(ARCADE_RUNTIME_DATA_OBJECTS) \
	$(BUILD)/native_course_arcade_preview_practice.o \
	$(BUILD)/native_course_arcade_preview_beginner.o \
	$(ARCADE_DYNAMIC_OBJECT) $(BUILD)/native_game.o \
	$(BUILD)/native_course_dynamic.o $(BUILD)/arcade_physics.o \
	$(BUILD)/native_course.o
ARCADE_INPUT_WINDUP_TEST_OBJECTS := $(BUILD)/arcade_input_windup_test.o \
	$(BUILD)/levels_arcade_preview.o \
	$(ARCADE_RUNTIME_DATA_OBJECTS) \
	$(BUILD)/native_course_arcade_preview_practice.o \
	$(BUILD)/native_course_arcade_preview_beginner.o \
	$(ARCADE_DYNAMIC_OBJECT) $(BUILD)/native_game.o \
	$(BUILD)/native_course_dynamic.o $(BUILD)/arcade_physics.o \
	$(BUILD)/native_course.o
ARCADE_INPUT_SDL_TEST_OBJECTS := $(BUILD)/arcade_input_sdl_test.o \
	$(BUILD)/levels_arcade_preview.o \
	$(ARCADE_RUNTIME_DATA_OBJECTS) \
	$(BUILD)/native_course_arcade_preview_practice.o \
	$(BUILD)/native_course_arcade_preview_beginner.o \
	$(ARCADE_DYNAMIC_OBJECT) $(BUILD)/native_game.o \
	$(BUILD)/native_course_dynamic.o $(BUILD)/arcade_physics.o \
	$(BUILD)/native_course.o
BEGINNER_STEP_RULE_TEST_OBJECTS := $(BUILD)/beginner_step_rule_test.o \
	$(BUILD)/levels_arcade_preview.o \
	$(ARCADE_RUNTIME_DATA_OBJECTS) \
	$(BUILD)/native_course_arcade_preview_practice.o \
	$(BUILD)/native_course_arcade_preview_beginner.o \
	$(ARCADE_DYNAMIC_OBJECT) \
	$(BUILD)/native_game.o $(BUILD)/levels.o \
	$(BUILD)/levels_beginner_intermediate.o $(BUILD)/levels_aerial_silly.o \
	$(BUILD)/levels_ultimate.o $(BUILD)/native_course.o \
	$(BUILD)/native_course_dynamic.o $(BUILD)/arcade_physics.o

.PHONY: all arcade-preview-assets clean check dist dist-core

all: $(BUILD)/marble-hd

$(BUILD):
	mkdir -p $@

$(BUILD)/%.o: src/%.c src/native_game.h src/native_course_dynamic.h \
		src/arcade_physics.h \
		src/screen_basis.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_course.o: src/native_course.c src/native_course.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_course_dynamic.o: src/native_course_dynamic.c \
		src/native_course_dynamic.h src/native_course.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/arcade_physics.o: src/arcade_physics.c src/arcade_physics.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_stream.o: src/native_arcade_stream.c \
		src/native_arcade_stream.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_respawn.o: src/native_arcade_respawn.c \
		src/native_arcade_respawn.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_occupancy.o: src/native_arcade_occupancy.c \
		src/native_arcade_occupancy.h src/native_arcade_actors.h \
		src/native_arcade_dispatch.h src/native_arcade_respawn.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_progress.o: src/native_arcade_progress.c \
		src/native_arcade_progress.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_actors.o: src/native_arcade_actors.c \
		src/native_arcade_actors.h src/native_arcade_player_lifecycle.h \
		src/arcade_physics.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_presentation.o: src/native_arcade_presentation.c \
		src/native_arcade_presentation.h src/native_arcade_actors.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_event_journal.o: \
		src/native_arcade_event_journal.c \
		src/native_arcade_event_journal.h src/native_arcade_actors.h \
		src/native_arcade_dispatch.h src/native_arcade_progress.h \
		src/arcade_physics.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_event_router.o: \
		src/native_arcade_event_router.c \
		src/native_arcade_event_router.h \
		src/native_arcade_event_journal.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_dispatch.o: src/native_arcade_dispatch.c \
		src/native_arcade_dispatch.h src/native_arcade_actors.h \
		src/arcade_physics.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_player_lifecycle.o: \
		src/native_arcade_player_lifecycle.c \
		src/native_arcade_player_lifecycle.h src/native_arcade_dispatch.h \
		src/native_arcade_actors.h src/arcade_physics.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_player_placement.o: \
		src/native_arcade_player_placement.c \
		src/native_arcade_player_placement.h \
		src/native_arcade_player_lifecycle.h \
		src/native_arcade_occupancy.h src/native_arcade_progress.h \
		src/native_arcade_respawn.h src/native_arcade_runtime.h \
		src/native_arcade_dispatch_tables.h \
		src/native_course.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_player_layer_noop.o: \
		src/native_arcade_player_layer_noop.c \
		src/native_arcade_player_layer_noop.h \
		src/native_arcade_player_placement.h \
		src/native_arcade_runtime.h src/native_course.h \
		src/native_course_dynamic.h src/native_arcade_dispatch_tables.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_later_layer.o: \
		src/native_arcade_later_layer.c \
		src/native_arcade_later_layer.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_silly_bonus_pool.o: \
		src/native_arcade_silly_bonus_pool.c \
		src/native_arcade_silly_bonus_pool.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_dispatch_tables.o: \
		src/native_arcade_dispatch_tables.c \
		src/native_arcade_dispatch_tables.h src/native_arcade_dispatch.h \
		src/native_arcade_actors.h src/arcade_physics.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_dispatch_tables_data.o: \
		src/native_arcade_dispatch_tables_data.c \
		src/native_arcade_dispatch_tables.h src/native_arcade_dispatch.h \
		src/native_arcade_actors.h src/arcade_physics.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_runtime.o: src/native_arcade_runtime.c \
		src/native_arcade_runtime.h src/native_arcade_progress.h \
		src/native_arcade_respawn.h src/native_arcade_stream.h \
		src/native_arcade_actors.h src/native_arcade_dispatch_tables.h \
		src/native_course_dynamic.h \
		src/native_course.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_player_body_transaction.o: \
		src/native_arcade_player_body_transaction.c \
		src/native_arcade_player_body_transaction.h \
		src/native_arcade_player_body_transaction_private.h \
		src/native_arcade_barrier.h src/native_arcade_barrier_private.h \
		src/native_arcade_progress.h \
		src/native_arcade_runtime.h src/native_arcade_dispatch_tables.h \
		src/native_course_dynamic.h \
		src/arcade_physics.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_contact_plan.o: \
		src/native_arcade_contact_plan.c \
		src/native_arcade_contact_plan.h \
		src/native_arcade_contact_plan_private.h \
		src/native_arcade_player_body_transaction.h \
		src/native_arcade_player_lifecycle.h \
		src/native_arcade_event_journal.h \
		src/native_arcade_actors.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_barrier.o: src/native_arcade_barrier.c \
		src/native_arcade_barrier.h src/native_arcade_barrier_private.h \
		src/native_course.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/audio_smoke_test.o: tests/audio_smoke.c src/audio.h src/native_game.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/audio_engine.o: src/audio_engine.c src/audio_engine.h src/audio_arcade_scores.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/audio.o: src/audio.c src/audio.h src/audio_engine.h src/audio_listener.h \
		src/native_game.h src/screen_basis.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/audio_engine_test.o: tests/audio_engine_test.c src/audio_engine.h \
		src/audio_listener.h src/screen_basis.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_game_test.o: tests/native_game_test.c src/native_game.h \
		src/arcade_physics.h src/render_view.h src/screen_basis.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(COURSE_FIXTURE_C) $(COURSE_FIXTURE_H) &: $(COURSE_FIXTURE_JSON) \
		tools/compile_courses.py src/native_course.h | $(BUILD)
	PYTHONDONTWRITEBYTECODE=1 python3 tools/compile_courses.py \
		$(COURSE_FIXTURE_JSON) --out-dir $(COURSE_GENERATED_DIR)

$(BUILD)/native_course_fixture.o: $(COURSE_FIXTURE_C) $(COURSE_FIXTURE_H) \
		src/native_course.h | $(BUILD)
	$(CC) $(CPPFLAGS) -I$(COURSE_GENERATED_DIR) $(CFLAGS) -c $(COURSE_FIXTURE_C) -o $@

$(BUILD)/native_course_test.o: tests/native_course_test.c src/native_course.h \
		$(COURSE_FIXTURE_H) | $(BUILD)
	$(CC) $(CPPFLAGS) -I$(COURSE_GENERATED_DIR) $(CFLAGS) -c $< -o $@

$(ARCADE_PREVIEW_PRACTICE_JSON) $(ARCADE_PREVIEW_BEGINNER_JSON) \
		$(ARCADE_PREVIEW_MANIFEST) &: \
		tools/course_extract/build_arcade_preview_courses.py \
		data/courses/review/arcade_practice.course-stage.json \
		data/courses/review/arcade_beginner.course-stage.json \
		data/courses/review/arcade_practice_beginner.native-map.json \
		data/courses/review/arcade_practice_beginner.dynamic.json
	PYTHONDONTWRITEBYTECODE=1 python3 \
		tools/course_extract/build_arcade_preview_courses.py \
		--out-dir $(ARCADE_PREVIEW_REVIEW_DIR)

$(ARCADE_PREVIEW_PRACTICE_C) $(ARCADE_PREVIEW_PRACTICE_H) &: \
		$(ARCADE_PREVIEW_PRACTICE_JSON) tools/compile_courses.py \
		src/native_course.h
	PYTHONDONTWRITEBYTECODE=1 python3 tools/compile_courses.py \
		$(ARCADE_PREVIEW_PRACTICE_JSON) --out-dir $(ARCADE_PREVIEW_GENERATED_DIR)

$(ARCADE_PREVIEW_BEGINNER_C) $(ARCADE_PREVIEW_BEGINNER_H) &: \
		$(ARCADE_PREVIEW_BEGINNER_JSON) tools/compile_courses.py \
		src/native_course.h
	PYTHONDONTWRITEBYTECODE=1 python3 tools/compile_courses.py \
		$(ARCADE_PREVIEW_BEGINNER_JSON) --out-dir $(ARCADE_PREVIEW_GENERATED_DIR)

arcade-preview-assets: $(ARCADE_PREVIEW_MANIFEST) \
		$(ARCADE_PREVIEW_PRACTICE_C) $(ARCADE_PREVIEW_PRACTICE_H) \
		$(ARCADE_PREVIEW_BEGINNER_C) $(ARCADE_PREVIEW_BEGINNER_H) \
		$(ARCADE_DYNAMIC_C) $(ARCADE_DYNAMIC_H)

$(ARCADE_DYNAMIC_C) $(ARCADE_DYNAMIC_H) &: \
		$(ARCADE_PREVIEW_PRACTICE_JSON) $(ARCADE_PREVIEW_BEGINNER_JSON) \
		data/courses/review/arcade_practice_beginner.dynamic.json \
		data/courses/review/arcade_practice_beginner.native-map.json \
		tools/course_extract/compile_arcade_dynamic_sidecars.py \
		tools/compile_courses.py src/native_course_dynamic.h
	PYTHONDONTWRITEBYTECODE=1 python3 \
		tools/course_extract/compile_arcade_dynamic_sidecars.py \
		--practice-course $(ARCADE_PREVIEW_PRACTICE_JSON) \
		--beginner-course $(ARCADE_PREVIEW_BEGINNER_JSON) \
		--out-dir $(ARCADE_PREVIEW_GENERATED_DIR)

$(BUILD)/native_main.o: src/native_main.c src/levels_arcade_preview.h \
		src/native_game.h src/native_course_dynamic.h src/screen_basis.h \
		src/arcade_input_windup.h src/arcade_input_sdl.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/levels_arcade_preview.o: src/levels_arcade_preview.c \
		src/levels_arcade_preview.h src/native_game.h src/native_course.h \
		src/native_course_dynamic.h src/native_arcade_runtime.h \
		src/native_arcade_dispatch_tables.h \
		$(ARCADE_DYNAMIC_H) $(ARCADE_PREVIEW_PRACTICE_H) \
		$(ARCADE_PREVIEW_BEGINNER_H) | $(BUILD)
	$(CC) $(CPPFLAGS) -I$(ARCADE_PREVIEW_GENERATED_DIR) $(CFLAGS) -c $< -o $@

$(BUILD)/native_course_arcade_preview_practice.o: \
		$(ARCADE_PREVIEW_PRACTICE_C) $(ARCADE_PREVIEW_PRACTICE_H) \
		src/native_course.h | $(BUILD)
	$(CC) $(CPPFLAGS) -I$(ARCADE_PREVIEW_GENERATED_DIR) $(CFLAGS) \
		-c $(ARCADE_PREVIEW_PRACTICE_C) -o $@

$(BUILD)/native_course_arcade_preview_beginner.o: \
		$(ARCADE_PREVIEW_BEGINNER_C) $(ARCADE_PREVIEW_BEGINNER_H) \
		src/native_course.h | $(BUILD)
	$(CC) $(CPPFLAGS) -I$(ARCADE_PREVIEW_GENERATED_DIR) $(CFLAGS) \
		-c $(ARCADE_PREVIEW_BEGINNER_C) -o $@

$(ARCADE_DYNAMIC_OBJECT): $(ARCADE_DYNAMIC_C) $(ARCADE_DYNAMIC_H) \
		src/native_course_dynamic.h src/native_course.h | $(BUILD)
	$(CC) $(CPPFLAGS) -I$(ARCADE_PREVIEW_GENERATED_DIR) $(CFLAGS) \
		-c $(ARCADE_DYNAMIC_C) -o $@

$(BUILD)/native_course_dynamic_test.o: tests/native_course_dynamic_test.c \
		src/native_course_dynamic.h src/native_course.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/arcade_physics_test.o: tests/arcade_physics_test.c \
		src/arcade_physics.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_barrier_test.o: tests/native_arcade_barrier_test.c \
		src/native_arcade_barrier.h src/native_course_dynamic.h \
		$(ARCADE_DYNAMIC_H) $(ARCADE_PREVIEW_PRACTICE_H) \
		$(ARCADE_PREVIEW_BEGINNER_H) | $(BUILD)
	$(CC) $(CPPFLAGS) -I$(ARCADE_PREVIEW_GENERATED_DIR) $(CFLAGS) \
		-c $< -o $@

$(BUILD)/native_arcade_stream_test.o: tests/native_arcade_stream_test.c \
		src/native_arcade_stream.h src/native_course_dynamic.h \
		src/native_course.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_respawn_test.o: tests/native_arcade_respawn_test.c \
		tests/native_arcade_respawn_fixture.h src/native_arcade_respawn.h | $(BUILD)
	$(CC) $(CPPFLAGS) -Itests $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_occupancy_test.o: tests/native_arcade_occupancy_test.c \
		src/native_arcade_occupancy.h src/native_arcade_actors.h \
		src/native_arcade_dispatch.h src/native_arcade_respawn.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_progress_test.o: tests/native_arcade_progress_test.c \
		tests/native_arcade_progress_fixture.h \
		src/native_arcade_progress.h | $(BUILD)
	$(CC) $(CPPFLAGS) -Itests $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_actors_test.o: tests/native_arcade_actors_test.c \
		src/native_arcade_actors.h src/native_arcade_player_lifecycle.h \
		src/arcade_physics.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_presentation_test.o: \
		tests/native_arcade_presentation_test.c \
		src/native_arcade_presentation.h src/native_arcade_actors.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_event_journal_test.o: \
		tests/native_arcade_event_journal_test.c \
		src/native_arcade_event_journal.h src/native_arcade_actors.h \
		src/native_arcade_dispatch.h src/native_arcade_progress.h \
		src/arcade_physics.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_event_router_test.o: \
		tests/native_arcade_event_router_test.c \
		src/native_arcade_event_router.h \
		src/native_arcade_event_journal.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_dispatch_test.o: tests/native_arcade_dispatch_test.c \
		src/native_arcade_dispatch.h src/native_arcade_actors.h \
		src/arcade_physics.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_player_lifecycle_test.o: \
		tests/native_arcade_player_lifecycle_test.c \
		src/native_arcade_player_lifecycle.h src/native_arcade_dispatch.h \
		src/native_arcade_actors.h src/arcade_physics.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_player_placement_test.o: \
		tests/native_arcade_player_placement_test.c \
		src/native_arcade_player_placement.h \
		src/native_arcade_player_lifecycle.h \
		src/native_arcade_occupancy.h src/native_arcade_progress.h \
		src/native_arcade_respawn.h src/native_course_dynamic.h \
		src/native_arcade_runtime.h src/native_arcade_dispatch_tables.h \
		src/levels_arcade_preview.h \
		$(ARCADE_DYNAMIC_H) | $(BUILD)
	$(CC) $(CPPFLAGS) -I$(ARCADE_PREVIEW_GENERATED_DIR) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_player_layer_noop_test.o: \
		tests/native_arcade_player_layer_noop_test.c \
		src/native_arcade_player_layer_noop.h \
		src/native_arcade_player_placement.h \
		src/native_arcade_player_lifecycle.h \
		src/native_arcade_occupancy.h src/native_arcade_progress.h \
		src/native_arcade_respawn.h src/native_course_dynamic.h \
		src/native_arcade_runtime.h src/native_arcade_dispatch_tables.h \
		src/levels_arcade_preview.h $(ARCADE_DYNAMIC_H) | $(BUILD)
	$(CC) $(CPPFLAGS) -I$(ARCADE_PREVIEW_GENERATED_DIR) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_later_layer_test.o: \
		tests/native_arcade_later_layer_test.c \
		src/native_arcade_later_layer.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_silly_bonus_pool_test.o: \
		tests/native_arcade_silly_bonus_pool_test.c \
		src/native_arcade_silly_bonus_pool.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_later_tables.o: \
		src/native_arcade_later_tables.c \
		src/native_arcade_later_tables.h \
		src/native_arcade_progress.h src/native_arcade_respawn.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_later_tables_test.o: \
		tests/native_arcade_later_tables_test.c \
		src/native_arcade_later_tables.h \
		src/native_arcade_progress.h src/native_arcade_respawn.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_silly_type0f_pool.o: \
		src/native_arcade_silly_type0f_pool.c \
		src/native_arcade_silly_type0f_pool.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_silly_type0f_pool_test.o: \
		tests/native_arcade_silly_type0f_pool_test.c \
		src/native_arcade_silly_type0f_pool.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_dispatch_tables_test.o: \
		tests/native_arcade_dispatch_tables_test.c \
		src/native_arcade_dispatch_tables.h src/native_arcade_dispatch.h \
		src/native_arcade_actors.h src/arcade_physics.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_transaction_contract_test.o: \
		tests/native_arcade_transaction_contract_test.c \
		src/native_arcade_occupancy.h src/native_arcade_dispatch.h \
		src/native_arcade_dispatch_tables.h src/native_arcade_actors.h \
		src/native_arcade_progress.h src/native_arcade_runtime.h \
		src/native_course_dynamic.h src/levels_arcade_preview.h \
		src/native_game.h $(ARCADE_DYNAMIC_H) | $(BUILD)
	$(CC) $(CPPFLAGS) -I$(ARCADE_PREVIEW_GENERATED_DIR) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_runtime_test.o: tests/native_arcade_runtime_test.c \
		src/native_arcade_runtime.h src/native_arcade_stream.h \
		src/native_arcade_actors.h src/native_arcade_dispatch_tables.h \
		src/native_course_dynamic.h \
		src/levels_arcade_preview.h $(ARCADE_DYNAMIC_H) | $(BUILD)
	$(CC) $(CPPFLAGS) -I$(ARCADE_PREVIEW_GENERATED_DIR) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_runtime_binding_test.o: \
		tests/native_arcade_runtime_binding_test.c \
		src/native_arcade_runtime.h src/native_arcade_progress.h \
		src/native_arcade_respawn.h src/native_arcade_actors.h \
		src/native_arcade_dispatch_tables.h \
		src/native_course_dynamic.h src/levels_arcade_preview.h \
		$(ARCADE_DYNAMIC_H) | $(BUILD)
	$(CC) $(CPPFLAGS) -I$(ARCADE_PREVIEW_GENERATED_DIR) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_player_body_transaction_test.o: \
		tests/native_arcade_player_body_transaction_test.c \
		tests/native_arcade_player_body_sampler_whitebox.h \
		src/native_arcade_player_body_transaction.h \
		src/native_arcade_dispatch_tables.h \
		src/levels_arcade_preview.h $(ARCADE_DYNAMIC_H) | $(BUILD)
	$(CC) $(CPPFLAGS) -I$(ARCADE_PREVIEW_GENERATED_DIR) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_player_body_sampler_whitebox.o: \
		tests/native_arcade_player_body_sampler_whitebox.c \
		tests/native_arcade_player_body_sampler_whitebox.h \
		src/native_arcade_player_body_transaction.h \
		src/native_arcade_player_body_transaction_private.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_contact_plan_test.o: \
		tests/native_arcade_contact_plan_test.c \
		src/native_arcade_contact_plan.h \
		src/native_arcade_contact_plan_private.h \
		src/native_arcade_player_body_transaction.h \
		src/native_arcade_player_lifecycle.h \
		src/native_arcade_event_journal.h \
		src/native_arcade_actors.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/arcade_input_sdl_test.o: tests/arcade_input_sdl_test.c \
		src/arcade_input_sdl.h src/arcade_input_windup.h src/levels_arcade_preview.h \
		src/native_game.h src/native_course.h src/native_course_dynamic.h \
		src/screen_basis.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/arcade_input_windup_test.o: tests/arcade_input_windup_test.c \
		src/arcade_input_windup.h src/levels_arcade_preview.h src/native_game.h \
		src/native_course.h src/native_course_dynamic.h src/screen_basis.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/levels_arcade_preview_test.o: tests/levels_arcade_preview_test.c \
		src/levels_arcade_preview.h src/native_game.h src/native_course.h \
		src/native_course_dynamic.h src/native_arcade_runtime.h \
		src/native_arcade_dispatch_tables.h \
		$(ARCADE_DYNAMIC_H) | $(BUILD)
	$(CC) $(CPPFLAGS) -I$(ARCADE_PREVIEW_GENERATED_DIR) $(CFLAGS) -c $< -o $@

$(BUILD)/beginner_step_rule_test.o: tests/beginner_step_rule_test.c \
		tests/support_capture_fixture.h \
		src/levels_arcade_preview.h src/native_game.h src/native_course.h \
		src/arcade_physics.h \
		src/screen_basis.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/marble-hd: $(NATIVE_OBJECTS) Makefile
	$(CC) $(LDFLAGS) $(NATIVE_OBJECTS) $(LDLIBS) -o $@

$(BUILD)/audio-smoke: $(AUDIO_SMOKE_OBJECTS)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) -o $@

$(BUILD)/audio-engine-test: $(AUDIO_ENGINE_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -lm -o $@

$(BUILD)/native-game-test: $(NATIVE_GAME_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -lm -o $@

$(BUILD)/native-course-test: $(NATIVE_COURSE_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -lm -o $@

$(BUILD)/native-course-dynamic-test: $(NATIVE_COURSE_DYNAMIC_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -lm -o $@

$(BUILD)/arcade-physics-test: $(ARCADE_PHYSICS_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -lm -o $@

$(BUILD)/native-arcade-stream-test: $(NATIVE_ARCADE_STREAM_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -lm -o $@

$(BUILD)/native-arcade-respawn-test: $(NATIVE_ARCADE_RESPAWN_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -o $@

$(BUILD)/native-arcade-occupancy-test: $(NATIVE_ARCADE_OCCUPANCY_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -o $@

$(BUILD)/native-arcade-progress-test: $(NATIVE_ARCADE_PROGRESS_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -o $@

$(BUILD)/native-arcade-actors-test: $(NATIVE_ARCADE_ACTORS_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -lm -o $@

$(BUILD)/native-arcade-presentation-test: \
		$(NATIVE_ARCADE_PRESENTATION_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -lm -o $@

$(BUILD)/native-arcade-event-journal-test: \
		$(NATIVE_ARCADE_EVENT_JOURNAL_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -o $@

$(BUILD)/native-arcade-event-router-test: \
		$(NATIVE_ARCADE_EVENT_ROUTER_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -o $@

$(BUILD)/native-arcade-barrier-test: $(NATIVE_ARCADE_BARRIER_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -lm -o $@

$(BUILD)/native-arcade-dispatch-test: $(NATIVE_ARCADE_DISPATCH_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -lm -o $@

$(BUILD)/native-arcade-player-lifecycle-test: \
		$(NATIVE_ARCADE_PLAYER_LIFECYCLE_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -o $@

$(BUILD)/native-arcade-player-placement-test: \
		$(NATIVE_ARCADE_PLAYER_PLACEMENT_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -lm -o $@

$(BUILD)/native-arcade-player-layer-noop-test: \
		$(NATIVE_ARCADE_PLAYER_LAYER_NOOP_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -lm -o $@

$(BUILD)/native-arcade-later-layer-test: \
		$(NATIVE_ARCADE_LATER_LAYER_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -o $@

$(BUILD)/native-arcade-silly-bonus-pool-test: \
		$(NATIVE_ARCADE_SILLY_BONUS_POOL_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -o $@

$(BUILD)/native-arcade-later-tables-test: \
		$(NATIVE_ARCADE_LATER_TABLES_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -o $@

$(BUILD)/native-arcade-silly-type0f-pool-test: \
		$(NATIVE_ARCADE_SILLY_TYPE0F_POOL_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -o $@

$(BUILD)/native-arcade-dispatch-tables-test: \
		$(NATIVE_ARCADE_DISPATCH_TABLES_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -o $@

$(BUILD)/native-arcade-transaction-contract-test: \
		$(NATIVE_ARCADE_TRANSACTION_CONTRACT_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -lm -o $@

$(BUILD)/native-arcade-runtime-test: $(NATIVE_ARCADE_RUNTIME_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -lm -o $@

$(BUILD)/native-arcade-runtime-binding-test: \
		$(NATIVE_ARCADE_RUNTIME_BINDING_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -lm -o $@

$(BUILD)/native-arcade-player-body-transaction-test: \
		$(NATIVE_ARCADE_PLAYER_BODY_TRANSACTION_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -lm -o $@

$(BUILD)/native-arcade-contact-plan-test: \
		$(NATIVE_ARCADE_CONTACT_PLAN_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -lm -o $@

$(BUILD)/levels-arcade-preview-test: $(ARCADE_PREVIEW_LEVEL_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -lm -o $@

$(BUILD)/arcade-input-sdl-test: $(ARCADE_INPUT_SDL_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) -o $@

$(BUILD)/arcade-input-windup-test: $(ARCADE_INPUT_WINDUP_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -lm -o $@

$(BUILD)/beginner-step-rule-test: $(BEGINNER_STEP_RULE_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -lm -o $@

check: $(BUILD)/marble-hd $(BUILD)/audio-smoke $(BUILD)/audio-engine-test \
	$(BUILD)/native-game-test $(BUILD)/native-course-test \
	$(BUILD)/native-course-dynamic-test $(BUILD)/arcade-physics-test \
	$(BUILD)/native-arcade-stream-test $(BUILD)/native-arcade-actors-test \
	$(BUILD)/native-arcade-presentation-test \
	$(BUILD)/native-arcade-event-journal-test \
	$(BUILD)/native-arcade-event-router-test \
	$(BUILD)/native-arcade-barrier-test \
	$(BUILD)/native-arcade-dispatch-test \
	$(BUILD)/native-arcade-player-lifecycle-test \
	$(BUILD)/native-arcade-player-placement-test \
	$(BUILD)/native-arcade-player-layer-noop-test \
	$(BUILD)/native-arcade-later-layer-test \
	$(BUILD)/native-arcade-silly-bonus-pool-test \
	$(BUILD)/native-arcade-later-tables-test \
	$(BUILD)/native-arcade-silly-type0f-pool-test \
	$(BUILD)/native-arcade-dispatch-tables-test \
	$(BUILD)/native-arcade-transaction-contract-test \
	$(BUILD)/native-arcade-runtime-test \
	$(BUILD)/native-arcade-runtime-binding-test \
	$(BUILD)/native-arcade-player-body-transaction-test \
	$(BUILD)/native-arcade-contact-plan-test \
	$(BUILD)/native-arcade-respawn-test \
	$(BUILD)/native-arcade-occupancy-test \
	$(BUILD)/native-arcade-progress-test \
	$(BUILD)/levels-arcade-preview-test $(BUILD)/beginner-step-rule-test \
	$(BUILD)/arcade-input-windup-test $(BUILD)/arcade-input-sdl-test \
	arcade-preview-assets
	PYTHONDONTWRITEBYTECODE=1 python3 tools/compile_courses.py \
		$(COURSE_FIXTURE_JSON) --out-dir $(COURSE_GENERATED_DIR) --check
	PYTHONDONTWRITEBYTECODE=1 python3 tests/course_compiler_test.py
	PYTHONDONTWRITEBYTECODE=1 python3 tests/course_extract_test.py
	PYTHONDONTWRITEBYTECODE=1 python3 tests/course_conversion_stage_test.py
	PYTHONDONTWRITEBYTECODE=1 python3 tests/course_dynamic_data_test.py
	PYTHONDONTWRITEBYTECODE=1 python3 tests/course_native_mapping_test.py
	PYTHONDONTWRITEBYTECODE=1 python3 tests/course_review_fixture_test.py
	PYTHONDONTWRITEBYTECODE=1 python3 \
		tools/course_extract/build_arcade_preview_courses.py \
		--out-dir $(ARCADE_PREVIEW_REVIEW_DIR) --check
	PYTHONDONTWRITEBYTECODE=1 python3 tools/compile_courses.py \
		$(ARCADE_PREVIEW_PRACTICE_JSON) --out-dir $(ARCADE_PREVIEW_GENERATED_DIR) --check
	PYTHONDONTWRITEBYTECODE=1 python3 tools/compile_courses.py \
		$(ARCADE_PREVIEW_BEGINNER_JSON) --out-dir $(ARCADE_PREVIEW_GENERATED_DIR) --check
	PYTHONDONTWRITEBYTECODE=1 python3 \
		tools/course_extract/compile_arcade_dynamic_sidecars.py \
		--practice-course $(ARCADE_PREVIEW_PRACTICE_JSON) \
		--beginner-course $(ARCADE_PREVIEW_BEGINNER_JSON) \
		--out-dir $(ARCADE_PREVIEW_GENERATED_DIR) --check
	PYTHONDONTWRITEBYTECODE=1 python3 tests/course_arcade_preview_test.py
	PYTHONDONTWRITEBYTECODE=1 python3 tests/course_arcade_dynamic_compiler_test.py
	sh tests/native_smoke.sh ./$(BUILD)/marble-hd
	SDL_AUDIODRIVER=dummy ./$(BUILD)/audio-smoke
	./$(BUILD)/audio-engine-test
	./$(BUILD)/native-game-test
	./$(BUILD)/native-course-test
	./$(BUILD)/native-course-dynamic-test
	./$(BUILD)/arcade-physics-test
	./$(BUILD)/native-arcade-stream-test
	./$(BUILD)/native-arcade-actors-test
	./$(BUILD)/native-arcade-presentation-test
	./$(BUILD)/native-arcade-event-journal-test
	./$(BUILD)/native-arcade-event-router-test
	./$(BUILD)/native-arcade-barrier-test
	./$(BUILD)/native-arcade-dispatch-test
	./$(BUILD)/native-arcade-player-lifecycle-test
	./$(BUILD)/native-arcade-player-placement-test
	./$(BUILD)/native-arcade-player-layer-noop-test
	./$(BUILD)/native-arcade-later-layer-test
	./$(BUILD)/native-arcade-silly-bonus-pool-test
	./$(BUILD)/native-arcade-later-tables-test
	./$(BUILD)/native-arcade-silly-type0f-pool-test
	./$(BUILD)/native-arcade-dispatch-tables-test
	./$(BUILD)/native-arcade-transaction-contract-test
	./$(BUILD)/native-arcade-runtime-test
	./$(BUILD)/native-arcade-runtime-binding-test
	./$(BUILD)/native-arcade-player-body-transaction-test
	./$(BUILD)/native-arcade-contact-plan-test
	./$(BUILD)/native-arcade-respawn-test
	./$(BUILD)/native-arcade-occupancy-test
	./$(BUILD)/native-arcade-progress-test
	./$(BUILD)/levels-arcade-preview-test
	./$(BUILD)/beginner-step-rule-test
	./$(BUILD)/arcade-input-windup-test
	./$(BUILD)/arcade-input-sdl-test

.PHONY: native-arcade-event-journal-check native-arcade-event-router-check \
	native-arcade-player-lifecycle-check native-arcade-player-placement-check \
	native-arcade-player-layer-noop-check native-arcade-later-layer-check \
	native-arcade-silly-bonus-pool-check \
	native-arcade-later-tables-check \
	native-arcade-silly-type0f-pool-check \
	native-arcade-barrier-check \
	native-arcade-player-body-transaction-check \
	native-arcade-contact-plan-check
native-arcade-event-journal-check: $(BUILD)/native-arcade-event-journal-test
	./$(BUILD)/native-arcade-event-journal-test

native-arcade-event-router-check: $(BUILD)/native-arcade-event-router-test
	./$(BUILD)/native-arcade-event-router-test

native-arcade-player-lifecycle-check: \
		$(BUILD)/native-arcade-player-lifecycle-test
	./$(BUILD)/native-arcade-player-lifecycle-test

native-arcade-player-placement-check: \
		$(BUILD)/native-arcade-player-placement-test
	./$(BUILD)/native-arcade-player-placement-test

native-arcade-player-layer-noop-check: \
		$(BUILD)/native-arcade-player-layer-noop-test
	./$(BUILD)/native-arcade-player-layer-noop-test

native-arcade-later-layer-check: \
		$(BUILD)/native-arcade-later-layer-test
	./$(BUILD)/native-arcade-later-layer-test

native-arcade-silly-bonus-pool-check: \
		$(BUILD)/native-arcade-silly-bonus-pool-test
	./$(BUILD)/native-arcade-silly-bonus-pool-test

native-arcade-later-tables-check: \
		$(BUILD)/native-arcade-later-tables-test
	./$(BUILD)/native-arcade-later-tables-test

native-arcade-silly-type0f-pool-check: \
		$(BUILD)/native-arcade-silly-type0f-pool-test
	./$(BUILD)/native-arcade-silly-type0f-pool-test

native-arcade-barrier-check: $(BUILD)/native-arcade-barrier-test
	./$(BUILD)/native-arcade-barrier-test

native-arcade-player-body-transaction-check: \
		$(BUILD)/native-arcade-player-body-transaction-test
	./$(BUILD)/native-arcade-player-body-transaction-test

native-arcade-contact-plan-check: \
		$(BUILD)/native-arcade-contact-plan-test
	./$(BUILD)/native-arcade-contact-plan-test

dist: CFLAGS := $(filter-out -Werror,$(CFLAGS))
dist: dist-core
	rm -f -- $(DIST_ARCHIVE)
	tar -C $(dir $(DIST_ROOT)) -czf $(DIST_ARCHIVE) $(notdir $(DIST_ROOT))
	@printf 'distribution: %s\n' $(DIST_ARCHIVE)

dist-core: $(BUILD)/marble-hd scripts/package_dist.sh
	sh scripts/package_dist.sh $(BUILD)/marble-hd $(DIST_ROOT) $(CURDIR)

clean:
	rm -rf $(BUILD)

-include render.mk

# render.mk owns its renderer list; this data relocation is added centrally.
$(BUILD)/hd-gpu-overlay-test: $(ARCADE_DYNAMIC_OBJECT) \
	$(ARCADE_RUNTIME_DATA_OBJECTS)

