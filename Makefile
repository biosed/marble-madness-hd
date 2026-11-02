CC ?= cc
CPPFLAGS += $(shell pkg-config --cflags sdl3) -Isrc
CFLAGS ?= -O2 -g
CFLAGS += -std=c11 -Wall -Wextra -Wpedantic -Werror -ffp-contract=off
LDFLAGS += -Wl,-rpath,'$$ORIGIN/lib'
LDLIBS += $(shell pkg-config --libs sdl3) -lm

BUILD := build
DIST_ROOT ?= $(CURDIR)/dist/marble-hd-$(shell uname -m)
DIST_ARCHIVE ?= $(DIST_ROOT).tar.gz
NATIVE_OBJECTS := $(BUILD)/native_main.o $(BUILD)/native_game.o $(BUILD)/native_render.o \
	$(BUILD)/audio.o $(BUILD)/audio_engine.o \
	$(BUILD)/levels.o $(BUILD)/levels_beginner_intermediate.o \
	$(BUILD)/levels_aerial_silly.o $(BUILD)/levels_ultimate.o
AUDIO_SMOKE_OBJECTS := $(BUILD)/audio_smoke_test.o $(BUILD)/audio.o \
	$(BUILD)/audio_engine.o $(BUILD)/native_game.o
AUDIO_ENGINE_TEST_OBJECTS := $(BUILD)/audio_engine_test.o $(BUILD)/audio_engine.o
NATIVE_GAME_TEST_OBJECTS := $(BUILD)/native_game_test.o $(BUILD)/native_game.o \
	$(BUILD)/levels.o $(BUILD)/levels_beginner_intermediate.o \
	$(BUILD)/levels_aerial_silly.o $(BUILD)/levels_ultimate.o

.PHONY: all clean check dist dist-core

all: $(BUILD)/marble-hd

$(BUILD):
	mkdir -p $@

$(BUILD)/%.o: src/%.c src/native_game.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/audio_smoke_test.o: tests/audio_smoke.c src/audio.h src/native_game.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/audio_engine.o: src/audio_engine.c src/audio_engine.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/audio.o: src/audio.c src/audio.h src/audio_engine.h src/audio_listener.h src/native_game.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/audio_engine_test.o: tests/audio_engine_test.c src/audio_engine.h src/audio_listener.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/native_game_test.o: tests/native_game_test.c src/native_game.h src/render_view.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/marble-hd: $(NATIVE_OBJECTS) Makefile
	$(CC) $(LDFLAGS) $(NATIVE_OBJECTS) $(LDLIBS) -o $@

$(BUILD)/audio-smoke: $(AUDIO_SMOKE_OBJECTS)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) -o $@

$(BUILD)/audio-engine-test: $(AUDIO_ENGINE_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -lm -o $@

$(BUILD)/native-game-test: $(NATIVE_GAME_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ -lm -o $@

check: $(BUILD)/marble-hd $(BUILD)/audio-smoke $(BUILD)/audio-engine-test \
	$(BUILD)/native-game-test
	sh tests/native_smoke.sh ./$(BUILD)/marble-hd
	SDL_AUDIODRIVER=dummy ./$(BUILD)/audio-smoke
	./$(BUILD)/audio-engine-test
	./$(BUILD)/native-game-test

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

