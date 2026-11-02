#ifndef MARBLE_NES_H
#define MARBLE_NES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "scene.h"

enum {
    NES_WIDTH = 256,
    NES_HEIGHT = 240,
    NES_FRAME_PIXELS = NES_WIDTH * NES_HEIGHT,
    NES_MAX_PRG = 512 * 1024,
};

enum NesButton {
    NES_BUTTON_A = 1u << 0,
    NES_BUTTON_B = 1u << 1,
    NES_BUTTON_SELECT = 1u << 2,
    NES_BUTTON_START = 1u << 3,
    NES_BUTTON_UP = 1u << 4,
    NES_BUTTON_DOWN = 1u << 5,
    NES_BUTTON_LEFT = 1u << 6,
    NES_BUTTON_RIGHT = 1u << 7,
};

typedef struct Cpu6502 {
    uint8_t a;
    uint8_t x;
    uint8_t y;
    uint8_t s;
    uint8_t p;
    uint16_t pc;
    uint64_t cycles;
    bool nmi_pending;
    bool irq_pending;
    bool jammed;
} Cpu6502;

typedef struct NesPpu {
    uint8_t ctrl;
    uint8_t mask;
    uint8_t status;
    uint8_t oam_addr;
    uint8_t read_buffer;
    uint8_t io_latch;
    uint16_t v;
    uint16_t t;
    uint8_t fine_x;
    bool write_toggle;
    int scanline;
    int dot;
    uint64_t frame_number;
    uint16_t line_v;
    int line_origin_x;
    bool frame_ready;
} NesPpu;

typedef struct Nes {
    Cpu6502 cpu;
    NesPpu ppu;

    uint8_t ram[2048];
    uint8_t nametable[2048];
    uint8_t palette[32];
    uint8_t oam[256];
    uint8_t chr[8192];
    uint8_t prg[NES_MAX_PRG];
    size_t prg_size;
    unsigned prg_32k_banks;
    uint8_t mapper_bank;
    uint8_t mapper_nt_page;

    uint8_t controller_state[2];
    uint8_t controller_shift[2];
    bool controller_strobe;

    uint32_t framebuffer[NES_FRAME_PIXELS];
    unsigned mapper;
    bool pal;
    unsigned ppu_ratio_accumulator;
    unsigned dma_stall;
    char error[256];
} Nes;

bool nes_load(Nes *nes, const char *path);
void nes_reset(Nes *nes);
bool nes_run_frame(Nes *nes);
void nes_set_controller(Nes *nes, unsigned player, uint8_t buttons);
void nes_capture_scene(Nes *nes, RenderScene *scene);
const char *nes_error(const Nes *nes);

#endif
