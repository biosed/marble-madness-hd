CC ?= cc
CPPFLAGS += $(shell pkg-config --cflags sdl3 sdl3-mixer) -Isrc
CFLAGS ?= -O2 -g
CFLAGS += -std=c11 -Wall -Wextra -Wpedantic -Werror -ffp-contract=off
LDLIBS += $(shell pkg-config --libs sdl3 sdl3-mixer) -lm

BUILD := build
NATIVE_OBJECTS := $(BUILD)/native_main.o $(BUILD)/native_game.o $(BUILD)/native_render.o \
	$(BUILD)/audio.o \
	$(BUILD)/levels.o $(BUILD)/levels_beginner_intermediate.o \
	$(BUILD)/levels_aerial_silly.o $(BUILD)/levels_ultimate.o
AUDIO_SMOKE_OBJECTS := $(BUILD)/audio_smoke_test.o $(BUILD)/audio.o \
	$(BUILD)/native_game.o

.PHONY: all clean check

all: $(BUILD)/marble-hd

$(BUILD):
	mkdir -p $@

$(BUILD)/%.o: src/%.c src/native_game.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/audio_smoke_test.o: tests/audio_smoke.c src/audio.h src/native_game.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/marble-hd: $(NATIVE_OBJECTS)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) -o $@

$(BUILD)/audio-smoke: $(AUDIO_SMOKE_OBJECTS)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) -o $@

check: $(BUILD)/marble-hd $(BUILD)/audio-smoke
	sh tests/native_smoke.sh ./$(BUILD)/marble-hd
	SDL_AUDIODRIVER=dummy ./$(BUILD)/audio-smoke

clean:
	rm -rf $(BUILD)

-include render.mk

