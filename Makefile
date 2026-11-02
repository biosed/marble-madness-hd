CC ?= cc
CPPFLAGS += $(shell pkg-config --cflags sdl3) -Isrc
CFLAGS ?= -O2 -g
CFLAGS += -std=c11 -Wall -Wextra -Wpedantic -Werror -ffp-contract=off
LDLIBS += $(shell pkg-config --libs sdl3) -lm

BUILD := build
NATIVE_OBJECTS := $(BUILD)/native_main.o $(BUILD)/native_game.o $(BUILD)/native_render.o \
	$(BUILD)/levels.o $(BUILD)/levels_beginner_intermediate.o \
	$(BUILD)/levels_aerial_silly.o $(BUILD)/levels_ultimate.o

.PHONY: all clean check

all: $(BUILD)/marble-hd

$(BUILD):
	mkdir -p $@

$(BUILD)/%.o: src/%.c src/native_game.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/marble-hd: $(NATIVE_OBJECTS)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) -o $@

check: $(BUILD)/marble-hd
	sh tests/native_smoke.sh ./$(BUILD)/marble-hd

clean:
	rm -rf $(BUILD)

-include render.mk

