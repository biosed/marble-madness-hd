CC ?= cc
CPPFLAGS += $(shell pkg-config --cflags sdl3 sdl3-mixer) -Isrc
CFLAGS ?= -O2 -g
CFLAGS += -std=c11 -Wall -Wextra -Wpedantic -Werror -ffp-contract=off
LDFLAGS += -Wl,-rpath,'$$ORIGIN/lib'
LDLIBS += $(shell pkg-config --libs sdl3 sdl3-mixer) -lm

BUILD := build
DIST_ROOT ?= $(CURDIR)/dist/marble-hd-$(shell uname -m)
DIST_ARCHIVE ?= $(DIST_ROOT).tar.gz
NATIVE_OBJECTS := $(BUILD)/native_main.o $(BUILD)/native_game.o $(BUILD)/native_render.o \
	$(BUILD)/audio.o \
	$(BUILD)/levels.o $(BUILD)/levels_beginner_intermediate.o \
	$(BUILD)/levels_aerial_silly.o $(BUILD)/levels_ultimate.o
AUDIO_SMOKE_OBJECTS := $(BUILD)/audio_smoke_test.o $(BUILD)/audio.o \
	$(BUILD)/native_game.o

.PHONY: all clean check dist dist-core

all: $(BUILD)/marble-hd

$(BUILD):
	mkdir -p $@

$(BUILD)/%.o: src/%.c src/native_game.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/audio_smoke_test.o: tests/audio_smoke.c src/audio.h src/native_game.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/marble-hd: $(NATIVE_OBJECTS) Makefile
	$(CC) $(LDFLAGS) $(NATIVE_OBJECTS) $(LDLIBS) -o $@

$(BUILD)/audio-smoke: $(AUDIO_SMOKE_OBJECTS)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) -o $@

check: $(BUILD)/marble-hd $(BUILD)/audio-smoke
	sh tests/native_smoke.sh ./$(BUILD)/marble-hd
	SDL_AUDIODRIVER=dummy ./$(BUILD)/audio-smoke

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

