ifeq ($(OS),Windows_NT)
CC ?= gcc
EXE := .exe
LDFLAGS += -static-libgcc
DIST_ROOT ?= $(CURDIR)/dist/marble-hd-win64
DIST_ARCHIVE ?= $(DIST_ROOT).zip
else
CC ?= cc
EXE :=
LDFLAGS += -Wl,-rpath,'$$ORIGIN/lib'
DIST_ROOT ?= $(CURDIR)/dist/marble-hd-$(shell uname -m)
DIST_ARCHIVE ?= $(DIST_ROOT).tar.gz
endif

CPPFLAGS += $(shell pkg-config --cflags sdl3) -Isrc
CFLAGS ?= -O2 -g
CFLAGS += -std=c11 -Wall -Wextra -Wpedantic -Werror -ffp-contract=off
LDLIBS += $(shell pkg-config --libs sdl3) -lm

BUILD := build
COURSE_FIXTURE_JSON := data/courses/fixtures/course_v1_fixture.json
COURSE_GENERATED_DIR := $(BUILD)/generated
COURSE_FIXTURE_C := $(COURSE_GENERATED_DIR)/native_course_fixture.c
COURSE_FIXTURE_H := $(COURSE_GENERATED_DIR)/native_course_fixture.h
ARCADE_GENERATED_DIR := $(BUILD)/generated/arcade
ARCADE_COURSE_SLUGS := practice beginner intermediate aerial silly ultimate
ARCADE_COURSE_JSONS := $(patsubst %,data/courses/arcade/arcade_%.course.json,$(ARCADE_COURSE_SLUGS))
ARCADE_COURSE_CS := $(patsubst %,$(ARCADE_GENERATED_DIR)/native_course_arcade_%.c,$(ARCADE_COURSE_SLUGS))
ARCADE_COURSE_HS := $(patsubst %,$(ARCADE_GENERATED_DIR)/native_course_arcade_%.h,$(ARCADE_COURSE_SLUGS))
ARCADE_DYNAMIC_PROGRAMS_JSON := data/courses/arcade/arcade_dynamic_programs.json
ARCADE_COURSES_DYNAMIC_C := $(ARCADE_GENERATED_DIR)/native_course_arcade_dynamic.c
ARCADE_COURSES_DYNAMIC_H := $(ARCADE_GENERATED_DIR)/native_course_arcade_dynamic.h
ARCADE_COURSE_OBJECTS := $(patsubst %,$(BUILD)/native_course_arcade_%.o,$(ARCADE_COURSE_SLUGS)) \
	$(BUILD)/native_course_arcade_dynamic.o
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
	$(BUILD)/native_arcade_later_tables.o \
	$(BUILD)/native_arcade_respawn.o \
	$(BUILD)/native_arcade_stream.o \
	$(BUILD)/native_arcade_actors.o \
	$(BUILD)/native_arcade_player_lifecycle.o \
	$(BUILD)/native_arcade_dispatch.o \
	$(BUILD)/native_arcade_dispatch_tables.o \
	$(BUILD)/native_arcade_dispatch_tables_data.o \
	$(BUILD)/native_arcade_occupancy.o
NATIVE_OBJECTS := $(BUILD)/native_main.o $(BUILD)/native_game.o $(BUILD)/native_render.o \
	$(BUILD)/audio.o $(BUILD)/audio_engine.o $(BUILD)/records.o \
	$(BUILD)/levels.o \
	$(ARCADE_COURSE_OBJECTS) \
	$(BUILD)/levels_arcade_preview.o \
	$(BUILD)/native_course_arcade_preview_practice.o \
	$(BUILD)/native_course_arcade_preview_beginner.o \
	$(ARCADE_DYNAMIC_OBJECT) \
	$(BUILD)/native_course.o $(BUILD)/native_course_dynamic.o \
	$(BUILD)/arcade_physics.o $(ARCADE_RUNTIME_DATA_OBJECTS)
AUDIO_SMOKE_OBJECTS := $(BUILD)/audio_smoke_test.o $(BUILD)/audio.o \
	$(BUILD)/audio_engine.o $(BUILD)/native_game.o $(BUILD)/native_course.o \
	$(BUILD)/native_course_dynamic.o $(BUILD)/arcade_physics.o \
	$(ARCADE_RUNTIME_DATA_OBJECTS)
AUDIO_ENGINE_TEST_OBJECTS := $(BUILD)/audio_engine_test.o $(BUILD)/audio_engine.o
RECORDS_TEST_OBJECTS := $(BUILD)/records_test.o $(BUILD)/records.o
NATIVE_GAME_TEST_OBJECTS := $(BUILD)/native_game_test.o $(BUILD)/native_game.o \
	$(BUILD)/levels.o \
	$(ARCADE_COURSE_OBJECTS) \
	$(BUILD)/native_course.o $(BUILD)/native_course_dynamic.o \
	$(BUILD)/arcade_physics.o $(ARCADE_RUNTIME_DATA_OBJECTS)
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
NATIVE_ARCADE_DISPATCH_TEST_OBJECTS := $(BUILD)/native_arcade_dispatch_test.o \
	$(BUILD)/native_arcade_dispatch.o $(BUILD)/native_arcade_actors.o \
	$(BUILD)/arcade_physics.o
NATIVE_ARCADE_PLAYER_LIFECYCLE_TEST_OBJECTS := \
	$(BUILD)/native_arcade_player_lifecycle_test.o \
	$(BUILD)/native_arcade_player_lifecycle.o \
	$(BUILD)/arcade_physics.o
NATIVE_ARCADE_LATER_TABLES_TEST_OBJECTS := \
	$(BUILD)/native_arcade_later_tables_test.o \
	$(BUILD)/native_arcade_later_tables.o \
	$(BUILD)/native_arcade_respawn.o \
	$(BUILD)/native_arcade_progress.o
NATIVE_ARCADE_DISPATCH_TABLES_TEST_OBJECTS := \
	$(BUILD)/native_arcade_dispatch_tables_test.o \
	$(BUILD)/native_arcade_dispatch_tables.o \
	$(BUILD)/native_arcade_dispatch_tables_data.o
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
	$(ARCADE_COURSE_OBJECTS) $(BUILD)/native_course.o \
	$(BUILD)/native_course_dynamic.o $(BUILD)/arcade_physics.o

.PHONY: all arcade-preview-assets clean check dist dist-core

all: $(BUILD)/marble-hd$(EXE)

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

define ARCADE_COURSE_RULE
$$(ARCADE_GENERATED_DIR)/native_course_arcade_$(1).c $$(ARCADE_GENERATED_DIR)/native_course_arcade_$(1).h &: \
		data/courses/arcade/arcade_$(1).course.json tools/compile_courses.py \
		src/native_course.h
	PYTHONDONTWRITEBYTECODE=1 python3 tools/compile_courses.py $$< --out-dir $$(ARCADE_GENERATED_DIR)

$$(BUILD)/native_course_arcade_$(1).o: \
		$$(ARCADE_GENERATED_DIR)/native_course_arcade_$(1).c \
		$$(ARCADE_GENERATED_DIR)/native_course_arcade_$(1).h \
		src/native_course.h | $$(BUILD)
	$$(CC) $$(CPPFLAGS) -I$$(ARCADE_GENERATED_DIR) $$(CFLAGS) -c $$< -o $$@
endef
$(foreach slug,$(ARCADE_COURSE_SLUGS),$(eval $(call ARCADE_COURSE_RULE,$(slug))))

$(ARCADE_COURSES_DYNAMIC_C) $(ARCADE_COURSES_DYNAMIC_H) &: \
		data/courses/arcade/arcade_practice.course.json \
		data/courses/arcade/arcade_beginner.course.json \
		data/courses/arcade/arcade_ultimate.course.json \
		$(ARCADE_DYNAMIC_PROGRAMS_JSON) \
		tools/course_extract/compile_arcade_courses_dynamic.py \
		tools/compile_courses.py src/native_course_dynamic.h
	PYTHONDONTWRITEBYTECODE=1 python3 \
		tools/course_extract/compile_arcade_courses_dynamic.py \
		--out-dir $(ARCADE_GENERATED_DIR)

$(BUILD)/native_course_arcade_dynamic.o: \
		$(ARCADE_COURSES_DYNAMIC_C) $(ARCADE_COURSES_DYNAMIC_H) \
		src/native_course_dynamic.h src/native_course.h | $(BUILD)
	$(CC) $(CPPFLAGS) -I$(ARCADE_GENERATED_DIR) $(CFLAGS) \
		-c $(ARCADE_COURSES_DYNAMIC_C) -o $@

$(BUILD)/levels.o: src/levels.c src/levels.h src/native_game.h \
		$(ARCADE_COURSE_HS) $(ARCADE_COURSES_DYNAMIC_H) | $(BUILD)
	$(CC) $(CPPFLAGS) -I$(ARCADE_GENERATED_DIR) $(CFLAGS) -c $< -o $@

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

$(BUILD)/native_arcade_dispatch.o: src/native_arcade_dispatch.c \
		src/native_arcade_dispatch.h src/native_arcade_actors.h \
		src/arcade_physics.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_player_lifecycle.o: \
		src/native_arcade_player_lifecycle.c \
		src/native_arcade_player_lifecycle.h src/native_arcade_dispatch.h \
		src/native_arcade_actors.h src/arcade_physics.h | $(BUILD)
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

$(BUILD)/audio_smoke_test.o: tests/audio_smoke.c src/audio.h src/native_game.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/audio_engine.o: src/audio_engine.c src/audio_engine.h src/audio_arcade_scores.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/audio.o: src/audio.c src/audio.h src/audio_engine.h src/audio_listener.h \
		src/native_game.h src/screen_basis.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/records.o: src/records.c src/records.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/records_test.o: tests/records_test.c src/records.h | $(BUILD)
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
		src/arcade_input_windup.h src/arcade_input_sdl.h src/records.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/levels_arcade_preview.o: src/levels_arcade_preview.c \
		src/levels_arcade_preview.h src/native_game.h src/native_course.h \
		src/native_course_dynamic.h \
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

$(BUILD)/native_arcade_dispatch_test.o: tests/native_arcade_dispatch_test.c \
		src/native_arcade_dispatch.h src/native_arcade_actors.h \
		src/arcade_physics.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_arcade_player_lifecycle_test.o: \
		tests/native_arcade_player_lifecycle_test.c \
		src/native_arcade_player_lifecycle.h src/native_arcade_dispatch.h \
		src/native_arcade_actors.h src/arcade_physics.h | $(BUILD)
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

$(BUILD)/native_arcade_dispatch_tables_test.o: \
		tests/native_arcade_dispatch_tables_test.c \
		src/native_arcade_dispatch_tables.h src/native_arcade_dispatch.h \
		src/native_arcade_actors.h src/arcade_physics.h | $(BUILD)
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
		src/native_course_dynamic.h \
		src/native_arcade_dispatch_tables.h \
		$(ARCADE_DYNAMIC_H) | $(BUILD)
	$(CC) $(CPPFLAGS) -I$(ARCADE_PREVIEW_GENERATED_DIR) $(CFLAGS) -c $< -o $@

$(BUILD)/beginner_step_rule_test.o: tests/beginner_step_rule_test.c \
		tests/support_capture_fixture.h \
		src/levels_arcade_preview.h src/native_game.h src/native_course.h \
		src/arcade_physics.h \
		src/screen_basis.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/marble-hd$(EXE): $(NATIVE_OBJECTS) Makefile
	$(CC) $(LDFLAGS) $(NATIVE_OBJECTS) $(LDLIBS) -o $@

$(BUILD)/audio-smoke$(EXE): $(AUDIO_SMOKE_OBJECTS)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) -o $@

$(BUILD)/audio-engine-test$(EXE): $(AUDIO_ENGINE_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -lm -o $@

$(BUILD)/records-test$(EXE): $(RECORDS_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -lm -o $@

$(BUILD)/native-game-test$(EXE): $(NATIVE_GAME_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -lm -o $@

$(BUILD)/native-course-test$(EXE): $(NATIVE_COURSE_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -lm -o $@

$(BUILD)/native-course-dynamic-test$(EXE): $(NATIVE_COURSE_DYNAMIC_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -lm -o $@

$(BUILD)/arcade-physics-test$(EXE): $(ARCADE_PHYSICS_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -lm -o $@

$(BUILD)/native-arcade-stream-test$(EXE): $(NATIVE_ARCADE_STREAM_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -lm -o $@

$(BUILD)/native-arcade-respawn-test$(EXE): $(NATIVE_ARCADE_RESPAWN_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -o $@

$(BUILD)/native-arcade-occupancy-test$(EXE): $(NATIVE_ARCADE_OCCUPANCY_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -o $@

$(BUILD)/native-arcade-progress-test$(EXE): $(NATIVE_ARCADE_PROGRESS_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -o $@

$(BUILD)/native-arcade-actors-test$(EXE): $(NATIVE_ARCADE_ACTORS_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -lm -o $@

$(BUILD)/native-arcade-dispatch-test$(EXE): $(NATIVE_ARCADE_DISPATCH_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -lm -o $@

$(BUILD)/native-arcade-player-lifecycle-test$(EXE): \
		$(NATIVE_ARCADE_PLAYER_LIFECYCLE_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -o $@

$(BUILD)/native-arcade-later-tables-test$(EXE): \
		$(NATIVE_ARCADE_LATER_TABLES_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -o $@

$(BUILD)/native-arcade-dispatch-tables-test$(EXE): \
		$(NATIVE_ARCADE_DISPATCH_TABLES_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -o $@

$(BUILD)/levels-arcade-preview-test$(EXE): $(ARCADE_PREVIEW_LEVEL_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -lm -o $@

$(BUILD)/arcade-input-sdl-test$(EXE): $(ARCADE_INPUT_SDL_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) -o $@

$(BUILD)/arcade-input-windup-test$(EXE): $(ARCADE_INPUT_WINDUP_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -lm -o $@

$(BUILD)/beginner-step-rule-test$(EXE): $(BEGINNER_STEP_RULE_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -lm -o $@

check: $(BUILD)/marble-hd$(EXE) $(BUILD)/audio-smoke$(EXE) $(BUILD)/audio-engine-test$(EXE) \
	$(BUILD)/records-test$(EXE) $(BUILD)/native-game-test$(EXE) $(BUILD)/native-course-test$(EXE) \
	$(BUILD)/native-course-dynamic-test$(EXE) $(BUILD)/arcade-physics-test$(EXE) \
	$(BUILD)/native-arcade-stream-test$(EXE) $(BUILD)/native-arcade-actors-test$(EXE) \
	$(BUILD)/native-arcade-dispatch-test$(EXE) \
	$(BUILD)/native-arcade-player-lifecycle-test$(EXE) \
	$(BUILD)/native-arcade-later-tables-test$(EXE) \
	$(BUILD)/native-arcade-dispatch-tables-test$(EXE) \
	$(BUILD)/native-arcade-respawn-test$(EXE) \
	$(BUILD)/native-arcade-occupancy-test$(EXE) \
	$(BUILD)/native-arcade-progress-test$(EXE) \
	$(BUILD)/levels-arcade-preview-test$(EXE) $(BUILD)/beginner-step-rule-test$(EXE) \
	$(BUILD)/arcade-input-windup-test$(EXE) $(BUILD)/arcade-input-sdl-test$(EXE) \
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
	@for json in $(ARCADE_COURSE_JSONS); do \
		PYTHONDONTWRITEBYTECODE=1 python3 tools/compile_courses.py \
			"$$json" --out-dir $(ARCADE_GENERATED_DIR) --check || exit 1; \
	done
	PYTHONDONTWRITEBYTECODE=1 python3 \
		tools/course_extract/compile_arcade_courses_dynamic.py \
		--out-dir $(ARCADE_GENERATED_DIR) --check
	PYTHONDONTWRITEBYTECODE=1 python3 tests/course_arcade_preview_test.py
	PYTHONDONTWRITEBYTECODE=1 python3 tests/course_arcade_dynamic_compiler_test.py
	sh tests/native_smoke.sh ./$(BUILD)/marble-hd$(EXE)
	SDL_AUDIODRIVER=dummy ./$(BUILD)/audio-smoke$(EXE)
	./$(BUILD)/audio-engine-test$(EXE)
	./$(BUILD)/records-test$(EXE)
	./$(BUILD)/native-game-test$(EXE)
	./$(BUILD)/native-course-test$(EXE)
	./$(BUILD)/native-course-dynamic-test$(EXE)
	./$(BUILD)/arcade-physics-test$(EXE)
	./$(BUILD)/native-arcade-stream-test$(EXE)
	./$(BUILD)/native-arcade-actors-test$(EXE)
	./$(BUILD)/native-arcade-dispatch-test$(EXE)
	./$(BUILD)/native-arcade-player-lifecycle-test$(EXE)
	./$(BUILD)/native-arcade-later-tables-test$(EXE)
	./$(BUILD)/native-arcade-dispatch-tables-test$(EXE)
	./$(BUILD)/native-arcade-respawn-test$(EXE)
	./$(BUILD)/native-arcade-occupancy-test$(EXE)
	./$(BUILD)/native-arcade-progress-test$(EXE)
	./$(BUILD)/levels-arcade-preview-test$(EXE)
	./$(BUILD)/beginner-step-rule-test$(EXE)
	./$(BUILD)/arcade-input-windup-test$(EXE)
	./$(BUILD)/arcade-input-sdl-test$(EXE)

.PHONY: native-arcade-player-lifecycle-check native-arcade-later-tables-check
native-arcade-player-lifecycle-check: \
		$(BUILD)/native-arcade-player-lifecycle-test$(EXE)
	./$(BUILD)/native-arcade-player-lifecycle-test$(EXE)

native-arcade-later-tables-check: \
		$(BUILD)/native-arcade-later-tables-test$(EXE)
	./$(BUILD)/native-arcade-later-tables-test$(EXE)

dist: CFLAGS := $(filter-out -Werror,$(CFLAGS))
dist: dist-core
	rm -f -- $(DIST_ARCHIVE)
ifeq ($(OS),Windows_NT)
	cd $(dir $(DIST_ROOT)) && PYTHONDONTWRITEBYTECODE=1 python3 -c "import shutil; shutil.make_archive('$(notdir $(basename $(DIST_ARCHIVE)))', 'zip', '.', '$(notdir $(DIST_ROOT))')"
else
	tar -C $(dir $(DIST_ROOT)) -czf $(DIST_ARCHIVE) $(notdir $(DIST_ROOT))
endif
	@printf 'distribution: %s\n' $(DIST_ARCHIVE)

dist-core: $(BUILD)/marble-hd$(EXE) scripts/package_dist.sh
	sh scripts/package_dist.sh $(BUILD)/marble-hd$(EXE) $(DIST_ROOT) $(CURDIR)

clean:
	rm -rf $(BUILD)

-include render.mk

# render.mk owns its renderer list; this data relocation is added centrally.
$(BUILD)/hd-gpu-overlay-test$(EXE): $(ARCADE_COURSE_OBJECTS) $(ARCADE_DYNAMIC_OBJECT) \
	$(ARCADE_RUNTIME_DATA_OBJECTS)

