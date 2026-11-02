#include "nes.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    FLAG_C = 0x01,
    FLAG_Z = 0x02,
    FLAG_I = 0x04,
    FLAG_D = 0x08,
    FLAG_B = 0x10,
    FLAG_U = 0x20,
    FLAG_V = 0x40,
    FLAG_N = 0x80,
};

static uint8_t bus_read(Nes *nes, uint16_t address);
static void bus_write(Nes *nes, uint16_t address, uint8_t value);
static unsigned cpu_step(Nes *nes);
static void ppu_tick(Nes *nes);

static void set_error(Nes *nes, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    vsnprintf(nes->error, sizeof(nes->error), format, args);
    va_end(args);
}

const char *nes_error(const Nes *nes)
{
    return nes->error[0] == '\0' ? "unknown error" : nes->error;
}

bool nes_load(Nes *nes, const char *path)
{
    uint8_t header[16];
    FILE *file;
    size_t prg_units;
    size_t chr_units;
    bool nes2;

    memset(nes, 0, sizeof(*nes));
    file = fopen(path, "rb");
    if (file == NULL) {
        set_error(nes, "cannot open %s: %s", path, strerror(errno));
        return false;
    }
    if (fread(header, 1, sizeof(header), file) != sizeof(header) ||
        memcmp(header, "NES\x1a", 4) != 0) {
        set_error(nes, "%s is not an iNES ROM", path);
        fclose(file);
        return false;
    }

    nes2 = (header[7] & 0x0c) == 0x08;
    prg_units = header[4];
    chr_units = header[5];
    if (nes2) {
        if ((header[9] & 0x0f) == 0x0f || (header[9] >> 4) == 0x0f) {
            set_error(nes, "NES 2.0 exponent-sized ROMs are not supported");
            fclose(file);
            return false;
        }
        prg_units |= (size_t)(header[9] & 0x0f) << 8;
        chr_units |= (size_t)(header[9] >> 4) << 8;
        nes->mapper = (unsigned)(header[6] >> 4) |
                      (unsigned)(header[7] & 0xf0) |
                      (unsigned)(header[8] & 0x0f) << 8;
        nes->pal = (header[12] & 0x03) == 1;
    } else {
        nes->mapper = (unsigned)(header[6] >> 4) | (unsigned)(header[7] & 0xf0);
        nes->pal = (header[9] & 1) != 0;
    }

    nes->prg_size = prg_units * 16384;
    if (nes->mapper != 7 || nes->prg_size == 0 || nes->prg_size > NES_MAX_PRG ||
        nes->prg_size % 32768 != 0 || chr_units != 0) {
        set_error(nes,
                  "unsupported cartridge: mapper=%u PRG=%zu CHR=%zu (expected mapper 7, "
                  "32 KiB-aligned PRG, CHR RAM)",
                  nes->mapper, nes->prg_size, chr_units * 8192);
        fclose(file);
        return false;
    }
    if ((header[6] & 0x04) != 0 && fseek(file, 512, SEEK_CUR) != 0) {
        set_error(nes, "failed to skip iNES trainer");
        fclose(file);
        return false;
    }
    if (fread(nes->prg, 1, nes->prg_size, file) != nes->prg_size) {
        set_error(nes, "truncated PRG data in %s", path);
        fclose(file);
        return false;
    }
    fclose(file);
    nes->prg_32k_banks = (unsigned)(nes->prg_size / 32768);
    nes_reset(nes);
    return true;
}

static uint8_t ppu_memory_read(Nes *nes, uint16_t address)
{
    address &= 0x3fff;
    if (address < 0x2000) {
        return nes->chr[address];
    }
    if (address < 0x3f00) {
        unsigned offset = address & 0x03ff;
        return nes->nametable[nes->mapper_nt_page * 0x400u + offset];
    }
    address &= 0x1f;
    if (address >= 0x10 && (address & 3) == 0) {
        address -= 0x10;
    }
    return nes->palette[address];
}

static void ppu_memory_write(Nes *nes, uint16_t address, uint8_t value)
{
    address &= 0x3fff;
    if (address < 0x2000) {
        nes->chr[address] = value;
        return;
    }
    if (address < 0x3f00) {
        unsigned offset = address & 0x03ff;
        nes->nametable[nes->mapper_nt_page * 0x400u + offset] = value;
        return;
    }
    address &= 0x1f;
    if (address >= 0x10 && (address & 3) == 0) {
        address -= 0x10;
    }
    nes->palette[address] = value & 0x3f;
}

static void reset_line_origin(Nes *nes)
{
    if (nes->ppu.scanline >= 0 && nes->ppu.scanline < NES_HEIGHT &&
        nes->ppu.dot >= 1 && nes->ppu.dot <= 256) {
        nes->ppu.line_v = nes->ppu.v;
        nes->ppu.line_origin_x = nes->ppu.dot - 1;
    }
}

static uint8_t ppu_register_read(Nes *nes, uint16_t address)
{
    NesPpu *ppu = &nes->ppu;
    uint8_t value;
    address = 0x2000 | (address & 7);
    switch (address) {
    case 0x2002:
        value = (ppu->status & 0xe0) | (ppu->io_latch & 0x1f);
        ppu->status &= (uint8_t)~0x80;
        ppu->write_toggle = false;
        ppu->io_latch = value;
        return value;
    case 0x2004:
        value = nes->oam[ppu->oam_addr];
        ppu->io_latch = value;
        return value;
    case 0x2007: {
        uint16_t v = ppu->v & 0x3fff;
        value = ppu_memory_read(nes, v);
        if (v < 0x3f00) {
            uint8_t buffered = ppu->read_buffer;
            ppu->read_buffer = value;
            value = buffered;
        } else {
            ppu->read_buffer = ppu_memory_read(nes, (uint16_t)(v - 0x1000));
        }
        ppu->v = (ppu->v + ((ppu->ctrl & 0x04) != 0 ? 32 : 1)) & 0x7fff;
        ppu->io_latch = value;
        return value;
    }
    default:
        return ppu->io_latch;
    }
}

static void ppu_register_write(Nes *nes, uint16_t address, uint8_t value)
{
    NesPpu *ppu = &nes->ppu;
    address = 0x2000 | (address & 7);
    ppu->io_latch = value;
    switch (address) {
    case 0x2000: {
        bool old_nmi = (ppu->ctrl & 0x80) != 0;
        ppu->ctrl = value;
        ppu->t = (ppu->t & 0x73ff) | ((uint16_t)(value & 3) << 10);
        if (!old_nmi && (value & 0x80) != 0 && (ppu->status & 0x80) != 0) {
            nes->cpu.nmi_pending = true;
        }
        break;
    }
    case 0x2001:
        ppu->mask = value;
        break;
    case 0x2003:
        ppu->oam_addr = value;
        break;
    case 0x2004:
        nes->oam[ppu->oam_addr++] = value;
        break;
    case 0x2005:
        if (!ppu->write_toggle) {
            ppu->fine_x = value & 7;
            ppu->t = (ppu->t & 0x7fe0) | (value >> 3);
        } else {
            ppu->t = (ppu->t & 0x0c1f) |
                     ((uint16_t)(value & 0xf8) << 2) |
                     ((uint16_t)(value & 7) << 12);
        }
        ppu->write_toggle = !ppu->write_toggle;
        break;
    case 0x2006:
        if (!ppu->write_toggle) {
            ppu->t = (ppu->t & 0x00ff) | ((uint16_t)(value & 0x3f) << 8);
        } else {
            ppu->t = (ppu->t & 0x7f00) | value;
            ppu->v = ppu->t;
            reset_line_origin(nes);
        }
        ppu->write_toggle = !ppu->write_toggle;
        break;
    case 0x2007:
        ppu_memory_write(nes, ppu->v, value);
        ppu->v = (ppu->v + ((ppu->ctrl & 0x04) != 0 ? 32 : 1)) & 0x7fff;
        break;
    default:
        break;
    }
}

static uint8_t controller_read(Nes *nes, unsigned player)
{
    uint8_t value;
    if (nes->controller_strobe) {
        value = nes->controller_state[player] & 1;
    } else {
        value = nes->controller_shift[player] & 1;
        nes->controller_shift[player] = (nes->controller_shift[player] >> 1) | 0x80;
    }
    return value | 0x40;
}

static uint8_t bus_read(Nes *nes, uint16_t address)
{
    if (address < 0x2000) {
        return nes->ram[address & 0x07ff];
    }
    if (address < 0x4000) {
        return ppu_register_read(nes, address);
    }
    if (address == 0x4016) {
        return controller_read(nes, 0);
    }
    if (address == 0x4017) {
        return controller_read(nes, 1);
    }
    if (address >= 0x8000) {
        size_t bank = nes->mapper_bank % nes->prg_32k_banks;
        return nes->prg[bank * 32768 + (address - 0x8000)];
    }
    return 0;
}

static void bus_write(Nes *nes, uint16_t address, uint8_t value)
{
    if (address < 0x2000) {
        nes->ram[address & 0x07ff] = value;
        return;
    }
    if (address < 0x4000) {
        ppu_register_write(nes, address, value);
        return;
    }
    if (address == 0x4014) {
        uint16_t source = (uint16_t)value << 8;
        unsigned i;
        for (i = 0; i < 256; ++i) {
            nes->oam[nes->ppu.oam_addr++] = bus_read(nes, (uint16_t)(source + i));
        }
        nes->dma_stall += 513 + (unsigned)(nes->cpu.cycles & 1);
        return;
    }
    if (address == 0x4016) {
        bool strobe = (value & 1) != 0;
        if (nes->controller_strobe && !strobe) {
            nes->controller_shift[0] = nes->controller_state[0];
            nes->controller_shift[1] = nes->controller_state[1];
        }
        nes->controller_strobe = strobe;
        if (strobe) {
            nes->controller_shift[0] = nes->controller_state[0];
            nes->controller_shift[1] = nes->controller_state[1];
        }
        return;
    }
    if (address >= 0x8000) {
        nes->mapper_bank = (value & 7) % nes->prg_32k_banks;
        nes->mapper_nt_page = (value >> 4) & 1;
    }
}

static const uint32_t nes_colors[64] = {
    0xff545454, 0xff001e74, 0xff081090, 0xff300088, 0xff440064, 0xff5c0030,
    0xff540400, 0xff3c1800, 0xff202a00, 0xff083a00, 0xff004000, 0xff003c00,
    0xff00323c, 0xff000000, 0xff000000, 0xff000000, 0xff989698, 0xff084cc4,
    0xff3032ec, 0xff5c1ee4, 0xff8814b0, 0xffa01464, 0xff982220, 0xff783c00,
    0xff545a00, 0xff287200, 0xff087c00, 0xff007628, 0xff006678, 0xff000000,
    0xff000000, 0xff000000, 0xffeceeec, 0xff4c9aec, 0xff787cec, 0xffb062ec,
    0xffe454ec, 0xffec58b4, 0xffec6a64, 0xffd48820, 0xffa0aa00, 0xff74c400,
    0xff4cd020, 0xff38cc6c, 0xff38b4cc, 0xff3c3c3c, 0xff000000, 0xff000000,
    0xffeceeec, 0xffa8ccec, 0xffbcbcec, 0xffd4b2ec, 0xffecaee4, 0xffecb4d0,
    0xffecc4b0, 0xffe4d4a0, 0xffccd884, 0xffb4e490, 0xffa8e4a0, 0xffa0e4b8,
    0xffa0d6e4, 0xffa0a2a0, 0xff000000, 0xff000000,
};

static uint16_t scrolled_tile_address(const NesPpu *ppu, int x)
{
    unsigned relative_x = (unsigned)(x - ppu->line_origin_x + ppu->fine_x);
    unsigned coarse = (ppu->line_v & 0x1f) + relative_x / 8;
    unsigned nt = (ppu->line_v >> 10) & 3;
    nt ^= (coarse / 32) & 1;
    coarse &= 31;
    return (uint16_t)(0x2000 | (nt << 10) | (ppu->line_v & 0x03e0) | coarse);
}

static uint8_t background_pixel(Nes *nes, int x, uint8_t *palette_index)
{
    NesPpu *ppu = &nes->ppu;
    uint16_t tile_address;
    uint16_t pattern_address;
    uint8_t tile;
    uint8_t low;
    uint8_t high;
    uint8_t pixel;
    unsigned relative_x;
    unsigned bit;
    unsigned coarse_x;
    unsigned coarse_y;
    uint16_t attribute_address;
    uint8_t attribute;
    unsigned shift;

    if ((ppu->mask & 0x08) == 0 || (x < 8 && (ppu->mask & 0x02) == 0)) {
        *palette_index = 0;
        return 0;
    }
    tile_address = scrolled_tile_address(ppu, x);
    tile = ppu_memory_read(nes, tile_address);
    relative_x = (unsigned)(x - ppu->line_origin_x + ppu->fine_x);
    bit = 7 - (relative_x & 7);
    pattern_address = (uint16_t)(((ppu->ctrl & 0x10) != 0 ? 0x1000 : 0) +
                                 (uint16_t)tile * 16 + ((ppu->line_v >> 12) & 7));
    low = ppu_memory_read(nes, pattern_address);
    high = ppu_memory_read(nes, (uint16_t)(pattern_address + 8));
    pixel = ((low >> bit) & 1) | (((high >> bit) & 1) << 1);
    if (pixel == 0) {
        *palette_index = 0;
        return 0;
    }
    coarse_x = tile_address & 0x1f;
    coarse_y = (tile_address >> 5) & 0x1f;
    attribute_address = (uint16_t)(0x23c0 | (tile_address & 0x0c00) |
                                   ((coarse_y >> 2) << 3) | (coarse_x >> 2));
    attribute = ppu_memory_read(nes, attribute_address);
    shift = ((coarse_y & 2) << 1) | (coarse_x & 2);
    *palette_index = (uint8_t)(((attribute >> shift) & 3) * 4 + pixel);
    return pixel;
}

static uint8_t sprite_pixel(Nes *nes, int x, int y, uint8_t *palette_index,
                            bool *behind_background, bool *sprite_zero)
{
    NesPpu *ppu = &nes->ppu;
    int height = (ppu->ctrl & 0x20) != 0 ? 16 : 8;
    unsigned visible = 0;
    unsigned sprite;

    if ((ppu->mask & 0x10) == 0 || (x < 8 && (ppu->mask & 0x04) == 0)) {
        return 0;
    }
    for (sprite = 0; sprite < 64; ++sprite) {
        uint8_t sy = nes->oam[sprite * 4];
        uint8_t tile = nes->oam[sprite * 4 + 1];
        uint8_t attributes = nes->oam[sprite * 4 + 2];
        uint8_t sx = nes->oam[sprite * 4 + 3];
        int row = y - ((int)sy + 1);
        int column = x - (int)sx;
        uint16_t pattern_address;
        unsigned bit;
        uint8_t low;
        uint8_t high;
        uint8_t pixel;

        if (row < 0 || row >= height) {
            continue;
        }
        if (visible++ >= 8) {
            ppu->status |= 0x20;
            break;
        }
        if (column < 0 || column >= 8) {
            continue;
        }
        if ((attributes & 0x80) != 0) {
            row = height - 1 - row;
        }
        if ((attributes & 0x40) != 0) {
            column = 7 - column;
        }
        if (height == 16) {
            unsigned table = tile & 1;
            tile &= 0xfe;
            if (row >= 8) {
                ++tile;
                row -= 8;
            }
            pattern_address = (uint16_t)(table * 0x1000 + (uint16_t)tile * 16 + row);
        } else {
            pattern_address = (uint16_t)(((ppu->ctrl & 0x08) != 0 ? 0x1000 : 0) +
                                         (uint16_t)tile * 16 + row);
        }
        bit = 7 - (unsigned)column;
        low = ppu_memory_read(nes, pattern_address);
        high = ppu_memory_read(nes, (uint16_t)(pattern_address + 8));
        pixel = ((low >> bit) & 1) | (((high >> bit) & 1) << 1);
        if (pixel != 0) {
            *palette_index = (uint8_t)(16 + (attributes & 3) * 4 + pixel);
            *behind_background = (attributes & 0x20) != 0;
            *sprite_zero = sprite == 0;
            return pixel;
        }
    }
    return 0;
}

static void render_pixel(Nes *nes, int x, int y)
{
    uint8_t bg_palette = 0;
    uint8_t sprite_palette = 0;
    uint8_t bg = background_pixel(nes, x, &bg_palette);
    bool behind = false;
    bool sprite_zero = false;
    uint8_t sprite = sprite_pixel(nes, x, y, &sprite_palette, &behind, &sprite_zero);
    uint8_t palette_index;
    uint8_t color;

    if (sprite_zero && sprite != 0 && bg != 0 && x < 255) {
        nes->ppu.status |= 0x40;
    }
    if (sprite != 0 && (bg == 0 || !behind)) {
        palette_index = sprite_palette;
    } else if (bg != 0) {
        palette_index = bg_palette;
    } else {
        palette_index = 0;
    }
    color = ppu_memory_read(nes, (uint16_t)(0x3f00 + palette_index)) & 0x3f;
    if ((nes->ppu.mask & 1) != 0) {
        color &= 0x30;
    }
    nes->framebuffer[y * NES_WIDTH + x] = nes_colors[color];
}

static void increment_scroll_x(NesPpu *ppu)
{
    if ((ppu->v & 0x001f) == 31) {
        ppu->v &= (uint16_t)~0x001f;
        ppu->v ^= 0x0400;
    } else {
        ++ppu->v;
    }
}

static void increment_scroll_y(NesPpu *ppu)
{
    if ((ppu->v & 0x7000) != 0x7000) {
        ppu->v += 0x1000;
    } else {
        unsigned y;
        ppu->v &= (uint16_t)~0x7000;
        y = (ppu->v & 0x03e0) >> 5;
        if (y == 29) {
            y = 0;
            ppu->v ^= 0x0800;
        } else if (y == 31) {
            y = 0;
        } else {
            ++y;
        }
        ppu->v = (ppu->v & (uint16_t)~0x03e0) | (uint16_t)(y << 5);
    }
}

static void ppu_tick(Nes *nes)
{
    NesPpu *ppu = &nes->ppu;
    bool rendering = (ppu->mask & 0x18) != 0;
    int pre_render = nes->pal ? 311 : 261;
    int scanlines = nes->pal ? 312 : 262;

    ++ppu->dot;
    if (ppu->scanline >= 0 && ppu->scanline < 240) {
        if (ppu->dot == 1) {
            ppu->line_v = ppu->v;
            ppu->line_origin_x = 0;
        }
        if (ppu->dot >= 1 && ppu->dot <= 256) {
            render_pixel(nes, ppu->dot - 1, ppu->scanline);
        }
    }
    if (rendering && (ppu->scanline < 240 || ppu->scanline == pre_render)) {
        if ((ppu->dot >= 1 && ppu->dot <= 256) ||
            (ppu->dot >= 321 && ppu->dot <= 336)) {
            if ((ppu->dot & 7) == 0) {
                increment_scroll_x(ppu);
            }
        }
        if (ppu->dot == 256) {
            increment_scroll_y(ppu);
        } else if (ppu->dot == 257) {
            ppu->v = (ppu->v & 0x7be0) | (ppu->t & 0x041f);
        } else if (ppu->scanline == pre_render && ppu->dot >= 280 && ppu->dot <= 304) {
            ppu->v = (ppu->v & 0x041f) | (ppu->t & 0x7be0);
        }
    }
    if (ppu->scanline == 241 && ppu->dot == 1) {
        ppu->status |= 0x80;
        ppu->frame_ready = true;
        ++ppu->frame_number;
        if ((ppu->ctrl & 0x80) != 0) {
            nes->cpu.nmi_pending = true;
        }
    }
    if (ppu->scanline == pre_render && ppu->dot == 1) {
        ppu->status &= (uint8_t)~0xe0;
    }
    if (ppu->dot > 340) {
        ppu->dot = 0;
        ++ppu->scanline;
        if (ppu->scanline >= scanlines) {
            ppu->scanline = 0;
        }
    }
}

static uint8_t cpu_fetch8(Nes *nes)
{
    return bus_read(nes, nes->cpu.pc++);
}

static uint16_t cpu_fetch16(Nes *nes)
{
    uint8_t low = cpu_fetch8(nes);
    uint8_t high = cpu_fetch8(nes);
    return (uint16_t)(low | ((uint16_t)high << 8));
}

static uint16_t cpu_read16(Nes *nes, uint16_t address)
{
    uint8_t low = bus_read(nes, address);
    uint8_t high = bus_read(nes, (uint16_t)(address + 1));
    return (uint16_t)(low | ((uint16_t)high << 8));
}

static uint16_t cpu_read16_bug(Nes *nes, uint16_t address)
{
    uint8_t low = bus_read(nes, address);
    uint16_t high_address = (address & 0xff00) | ((address + 1) & 0x00ff);
    uint8_t high = bus_read(nes, high_address);
    return (uint16_t)(low | ((uint16_t)high << 8));
}

static void cpu_set_nz(Cpu6502 *cpu, uint8_t value)
{
    cpu->p = (cpu->p & (uint8_t)~(FLAG_N | FLAG_Z)) |
             (value == 0 ? FLAG_Z : 0) | (value & FLAG_N);
}

static void cpu_push(Nes *nes, uint8_t value)
{
    bus_write(nes, (uint16_t)(0x0100 | nes->cpu.s), value);
    --nes->cpu.s;
}

static uint8_t cpu_pull(Nes *nes)
{
    ++nes->cpu.s;
    return bus_read(nes, (uint16_t)(0x0100 | nes->cpu.s));
}

static void cpu_push16(Nes *nes, uint16_t value)
{
    cpu_push(nes, (uint8_t)(value >> 8));
    cpu_push(nes, (uint8_t)value);
}

static uint16_t cpu_pull16(Nes *nes)
{
    uint8_t low = cpu_pull(nes);
    uint8_t high = cpu_pull(nes);
    return (uint16_t)(low | ((uint16_t)high << 8));
}

static uint16_t address_zp(Nes *nes)
{
    return cpu_fetch8(nes);
}

static uint16_t address_zpx(Nes *nes)
{
    return (uint8_t)(cpu_fetch8(nes) + nes->cpu.x);
}

static uint16_t address_zpy(Nes *nes)
{
    return (uint8_t)(cpu_fetch8(nes) + nes->cpu.y);
}

static uint16_t address_abs(Nes *nes)
{
    return cpu_fetch16(nes);
}

static uint16_t address_absx(Nes *nes, bool *crossed)
{
    uint16_t base = cpu_fetch16(nes);
    uint16_t result = (uint16_t)(base + nes->cpu.x);
    *crossed = (base & 0xff00) != (result & 0xff00);
    return result;
}

static uint16_t address_absy(Nes *nes, bool *crossed)
{
    uint16_t base = cpu_fetch16(nes);
    uint16_t result = (uint16_t)(base + nes->cpu.y);
    *crossed = (base & 0xff00) != (result & 0xff00);
    return result;
}

static uint16_t address_indx(Nes *nes)
{
    uint8_t pointer = (uint8_t)(cpu_fetch8(nes) + nes->cpu.x);
    uint8_t low = bus_read(nes, pointer);
    uint8_t high = bus_read(nes, (uint8_t)(pointer + 1));
    return (uint16_t)(low | ((uint16_t)high << 8));
}

static uint16_t address_indy(Nes *nes, bool *crossed)
{
    uint8_t pointer = cpu_fetch8(nes);
    uint16_t base = (uint16_t)(bus_read(nes, pointer) |
                               ((uint16_t)bus_read(nes, (uint8_t)(pointer + 1)) << 8));
    uint16_t result = (uint16_t)(base + nes->cpu.y);
    *crossed = (base & 0xff00) != (result & 0xff00);
    return result;
}

static void cpu_compare(Cpu6502 *cpu, uint8_t left, uint8_t right)
{
    uint8_t result = (uint8_t)(left - right);
    cpu->p = (cpu->p & (uint8_t)~FLAG_C) | (left >= right ? FLAG_C : 0);
    cpu_set_nz(cpu, result);
}

static void cpu_adc(Cpu6502 *cpu, uint8_t value)
{
    unsigned carry = (cpu->p & FLAG_C) != 0;
    unsigned result = (unsigned)cpu->a + value + carry;
    uint8_t byte = (uint8_t)result;
    cpu->p = (cpu->p & (uint8_t)~(FLAG_C | FLAG_V)) |
             (result > 0xff ? FLAG_C : 0) |
             (((~(cpu->a ^ value) & (cpu->a ^ byte)) & 0x80) != 0 ? FLAG_V : 0);
    cpu->a = byte;
    cpu_set_nz(cpu, cpu->a);
}

static void cpu_sbc(Cpu6502 *cpu, uint8_t value)
{
    cpu_adc(cpu, (uint8_t)~value);
}

static uint8_t cpu_asl(Cpu6502 *cpu, uint8_t value)
{
    cpu->p = (cpu->p & (uint8_t)~FLAG_C) | ((value & 0x80) != 0 ? FLAG_C : 0);
    value <<= 1;
    cpu_set_nz(cpu, value);
    return value;
}

static uint8_t cpu_lsr(Cpu6502 *cpu, uint8_t value)
{
    cpu->p = (cpu->p & (uint8_t)~FLAG_C) | (value & 1);
    value >>= 1;
    cpu_set_nz(cpu, value);
    return value;
}

static uint8_t cpu_rol(Cpu6502 *cpu, uint8_t value)
{
    unsigned carry = (cpu->p & FLAG_C) != 0;
    cpu->p = (cpu->p & (uint8_t)~FLAG_C) | ((value & 0x80) != 0 ? FLAG_C : 0);
    value = (uint8_t)((value << 1) | carry);
    cpu_set_nz(cpu, value);
    return value;
}

static uint8_t cpu_ror(Cpu6502 *cpu, uint8_t value)
{
    unsigned carry = (cpu->p & FLAG_C) != 0;
    cpu->p = (cpu->p & (uint8_t)~FLAG_C) | (value & 1);
    value = (uint8_t)((value >> 1) | (carry << 7));
    cpu_set_nz(cpu, value);
    return value;
}

static unsigned cpu_branch(Nes *nes, bool condition)
{
    int8_t offset = (int8_t)cpu_fetch8(nes);
    unsigned cycles = 2;
    if (condition) {
        uint16_t old = nes->cpu.pc;
        nes->cpu.pc = (uint16_t)(nes->cpu.pc + offset);
        ++cycles;
        if ((old & 0xff00) != (nes->cpu.pc & 0xff00)) {
            ++cycles;
        }
    }
    return cycles;
}

static unsigned cpu_interrupt(Nes *nes, uint16_t vector)
{
    cpu_push16(nes, nes->cpu.pc);
    cpu_push(nes, (nes->cpu.p & (uint8_t)~FLAG_B) | FLAG_U);
    nes->cpu.p |= FLAG_I;
    nes->cpu.pc = cpu_read16(nes, vector);
    return 7;
}

static uint8_t cpu_rmw_read(Nes *nes, uint16_t address)
{
    uint8_t value = bus_read(nes, address);
    bus_write(nes, address, value);
    return value;
}

static unsigned finish_step(Nes *nes, unsigned cycles)
{
    if (nes->dma_stall != 0) {
        cycles += nes->dma_stall;
        nes->dma_stall = 0;
    }
    nes->cpu.cycles += cycles;
    return cycles;
}

#define READ_OP(OP, VALUE) do { nes->cpu.a OP (VALUE); cpu_set_nz(&nes->cpu, nes->cpu.a); } while (0)
#define WRITE_RMW(ADDRESS, FUNCTION) do {                 \
    uint16_t rmw_address_ = (ADDRESS);                    \
    uint8_t rmw_value_ = cpu_rmw_read(nes, rmw_address_); \
    rmw_value_ = FUNCTION(&nes->cpu, rmw_value_);         \
    bus_write(nes, rmw_address_, rmw_value_);             \
} while (0)

static unsigned cpu_step(Nes *nes)
{
    Cpu6502 *cpu = &nes->cpu;
    uint8_t opcode;
    uint16_t address;
    uint8_t value;
    bool crossed = false;
    unsigned cycles;

    if (cpu->nmi_pending) {
        cpu->nmi_pending = false;
        return finish_step(nes, cpu_interrupt(nes, 0xfffa));
    }
    if (cpu->irq_pending && (cpu->p & FLAG_I) == 0) {
        cpu->irq_pending = false;
        return finish_step(nes, cpu_interrupt(nes, 0xfffe));
    }
    opcode = cpu_fetch8(nes);
    switch (opcode) {
    case 0x00:
        ++cpu->pc;
        cpu_push16(nes, cpu->pc);
        cpu_push(nes, cpu->p | FLAG_B | FLAG_U);
        cpu->p |= FLAG_I;
        cpu->pc = cpu_read16(nes, 0xfffe);
        cycles = 7;
        break;

    /* ORA */
    case 0x01: READ_OP(|=, bus_read(nes, address_indx(nes))); cycles = 6; break;
    case 0x05: READ_OP(|=, bus_read(nes, address_zp(nes))); cycles = 3; break;
    case 0x09: READ_OP(|=, cpu_fetch8(nes)); cycles = 2; break;
    case 0x0d: READ_OP(|=, bus_read(nes, address_abs(nes))); cycles = 4; break;
    case 0x11: address = address_indy(nes, &crossed); READ_OP(|=, bus_read(nes, address)); cycles = 5 + crossed; break;
    case 0x15: READ_OP(|=, bus_read(nes, address_zpx(nes))); cycles = 4; break;
    case 0x19: address = address_absy(nes, &crossed); READ_OP(|=, bus_read(nes, address)); cycles = 4 + crossed; break;
    case 0x1d: address = address_absx(nes, &crossed); READ_OP(|=, bus_read(nes, address)); cycles = 4 + crossed; break;

    /* AND */
    case 0x21: READ_OP(&=, bus_read(nes, address_indx(nes))); cycles = 6; break;
    case 0x25: READ_OP(&=, bus_read(nes, address_zp(nes))); cycles = 3; break;
    case 0x29: READ_OP(&=, cpu_fetch8(nes)); cycles = 2; break;
    case 0x2d: READ_OP(&=, bus_read(nes, address_abs(nes))); cycles = 4; break;
    case 0x31: address = address_indy(nes, &crossed); READ_OP(&=, bus_read(nes, address)); cycles = 5 + crossed; break;
    case 0x35: READ_OP(&=, bus_read(nes, address_zpx(nes))); cycles = 4; break;
    case 0x39: address = address_absy(nes, &crossed); READ_OP(&=, bus_read(nes, address)); cycles = 4 + crossed; break;
    case 0x3d: address = address_absx(nes, &crossed); READ_OP(&=, bus_read(nes, address)); cycles = 4 + crossed; break;

    /* EOR */
    case 0x41: READ_OP(^=, bus_read(nes, address_indx(nes))); cycles = 6; break;
    case 0x45: READ_OP(^=, bus_read(nes, address_zp(nes))); cycles = 3; break;
    case 0x49: READ_OP(^=, cpu_fetch8(nes)); cycles = 2; break;
    case 0x4d: READ_OP(^=, bus_read(nes, address_abs(nes))); cycles = 4; break;
    case 0x51: address = address_indy(nes, &crossed); READ_OP(^=, bus_read(nes, address)); cycles = 5 + crossed; break;
    case 0x55: READ_OP(^=, bus_read(nes, address_zpx(nes))); cycles = 4; break;
    case 0x59: address = address_absy(nes, &crossed); READ_OP(^=, bus_read(nes, address)); cycles = 4 + crossed; break;
    case 0x5d: address = address_absx(nes, &crossed); READ_OP(^=, bus_read(nes, address)); cycles = 4 + crossed; break;

    /* ADC */
    case 0x61: cpu_adc(cpu, bus_read(nes, address_indx(nes))); cycles = 6; break;
    case 0x65: cpu_adc(cpu, bus_read(nes, address_zp(nes))); cycles = 3; break;
    case 0x69: cpu_adc(cpu, cpu_fetch8(nes)); cycles = 2; break;
    case 0x6d: cpu_adc(cpu, bus_read(nes, address_abs(nes))); cycles = 4; break;
    case 0x71: address = address_indy(nes, &crossed); cpu_adc(cpu, bus_read(nes, address)); cycles = 5 + crossed; break;
    case 0x75: cpu_adc(cpu, bus_read(nes, address_zpx(nes))); cycles = 4; break;
    case 0x79: address = address_absy(nes, &crossed); cpu_adc(cpu, bus_read(nes, address)); cycles = 4 + crossed; break;
    case 0x7d: address = address_absx(nes, &crossed); cpu_adc(cpu, bus_read(nes, address)); cycles = 4 + crossed; break;

    /* SBC */
    case 0xe1: cpu_sbc(cpu, bus_read(nes, address_indx(nes))); cycles = 6; break;
    case 0xe5: cpu_sbc(cpu, bus_read(nes, address_zp(nes))); cycles = 3; break;
    case 0xe9: case 0xeb: cpu_sbc(cpu, cpu_fetch8(nes)); cycles = 2; break;
    case 0xed: cpu_sbc(cpu, bus_read(nes, address_abs(nes))); cycles = 4; break;
    case 0xf1: address = address_indy(nes, &crossed); cpu_sbc(cpu, bus_read(nes, address)); cycles = 5 + crossed; break;
    case 0xf5: cpu_sbc(cpu, bus_read(nes, address_zpx(nes))); cycles = 4; break;
    case 0xf9: address = address_absy(nes, &crossed); cpu_sbc(cpu, bus_read(nes, address)); cycles = 4 + crossed; break;
    case 0xfd: address = address_absx(nes, &crossed); cpu_sbc(cpu, bus_read(nes, address)); cycles = 4 + crossed; break;

    /* ASL */
    case 0x06: WRITE_RMW(address_zp(nes), cpu_asl); cycles = 5; break;
    case 0x0a: cpu->a = cpu_asl(cpu, cpu->a); cycles = 2; break;
    case 0x0e: WRITE_RMW(address_abs(nes), cpu_asl); cycles = 6; break;
    case 0x16: WRITE_RMW(address_zpx(nes), cpu_asl); cycles = 6; break;
    case 0x1e: address = address_absx(nes, &crossed); WRITE_RMW(address, cpu_asl); cycles = 7; break;

    /* ROL */
    case 0x26: WRITE_RMW(address_zp(nes), cpu_rol); cycles = 5; break;
    case 0x2a: cpu->a = cpu_rol(cpu, cpu->a); cycles = 2; break;
    case 0x2e: WRITE_RMW(address_abs(nes), cpu_rol); cycles = 6; break;
    case 0x36: WRITE_RMW(address_zpx(nes), cpu_rol); cycles = 6; break;
    case 0x3e: address = address_absx(nes, &crossed); WRITE_RMW(address, cpu_rol); cycles = 7; break;

    /* LSR */
    case 0x46: WRITE_RMW(address_zp(nes), cpu_lsr); cycles = 5; break;
    case 0x4a: cpu->a = cpu_lsr(cpu, cpu->a); cycles = 2; break;
    case 0x4e: WRITE_RMW(address_abs(nes), cpu_lsr); cycles = 6; break;
    case 0x56: WRITE_RMW(address_zpx(nes), cpu_lsr); cycles = 6; break;
    case 0x5e: address = address_absx(nes, &crossed); WRITE_RMW(address, cpu_lsr); cycles = 7; break;

    /* ROR */
    case 0x66: WRITE_RMW(address_zp(nes), cpu_ror); cycles = 5; break;
    case 0x6a: cpu->a = cpu_ror(cpu, cpu->a); cycles = 2; break;
    case 0x6e: WRITE_RMW(address_abs(nes), cpu_ror); cycles = 6; break;
    case 0x76: WRITE_RMW(address_zpx(nes), cpu_ror); cycles = 6; break;
    case 0x7e: address = address_absx(nes, &crossed); WRITE_RMW(address, cpu_ror); cycles = 7; break;

    /* BIT */
    case 0x24: case 0x2c:
        value = bus_read(nes, opcode == 0x24 ? address_zp(nes) : address_abs(nes));
        cpu->p = (cpu->p & (uint8_t)~(FLAG_N | FLAG_V | FLAG_Z)) |
                 (value & (FLAG_N | FLAG_V)) | ((cpu->a & value) == 0 ? FLAG_Z : 0);
        cycles = opcode == 0x24 ? 3 : 4;
        break;

    /* Branches */
    case 0x10: cycles = cpu_branch(nes, (cpu->p & FLAG_N) == 0); break;
    case 0x30: cycles = cpu_branch(nes, (cpu->p & FLAG_N) != 0); break;
    case 0x50: cycles = cpu_branch(nes, (cpu->p & FLAG_V) == 0); break;
    case 0x70: cycles = cpu_branch(nes, (cpu->p & FLAG_V) != 0); break;
    case 0x90: cycles = cpu_branch(nes, (cpu->p & FLAG_C) == 0); break;
    case 0xb0: cycles = cpu_branch(nes, (cpu->p & FLAG_C) != 0); break;
    case 0xd0: cycles = cpu_branch(nes, (cpu->p & FLAG_Z) == 0); break;
    case 0xf0: cycles = cpu_branch(nes, (cpu->p & FLAG_Z) != 0); break;

    /* Jumps, calls, returns. */
    case 0x20:
        address = address_abs(nes);
        cpu_push16(nes, (uint16_t)(cpu->pc - 1));
        cpu->pc = address;
        cycles = 6;
        break;
    case 0x40:
        cpu->p = (cpu_pull(nes) & (uint8_t)~FLAG_B) | FLAG_U;
        cpu->pc = cpu_pull16(nes);
        cycles = 6;
        break;
    case 0x4c: cpu->pc = address_abs(nes); cycles = 3; break;
    case 0x60: cpu->pc = (uint16_t)(cpu_pull16(nes) + 1); cycles = 6; break;
    case 0x6c: cpu->pc = cpu_read16_bug(nes, address_abs(nes)); cycles = 5; break;

    /* Stores. */
    case 0x81: bus_write(nes, address_indx(nes), cpu->a); cycles = 6; break;
    case 0x84: bus_write(nes, address_zp(nes), cpu->y); cycles = 3; break;
    case 0x85: bus_write(nes, address_zp(nes), cpu->a); cycles = 3; break;
    case 0x86: bus_write(nes, address_zp(nes), cpu->x); cycles = 3; break;
    case 0x8c: bus_write(nes, address_abs(nes), cpu->y); cycles = 4; break;
    case 0x8d: bus_write(nes, address_abs(nes), cpu->a); cycles = 4; break;
    case 0x8e: bus_write(nes, address_abs(nes), cpu->x); cycles = 4; break;
    case 0x91: address = address_indy(nes, &crossed); bus_write(nes, address, cpu->a); cycles = 6; break;
    case 0x94: bus_write(nes, address_zpx(nes), cpu->y); cycles = 4; break;
    case 0x95: bus_write(nes, address_zpx(nes), cpu->a); cycles = 4; break;
    case 0x96: bus_write(nes, address_zpy(nes), cpu->x); cycles = 4; break;
    case 0x99: address = address_absy(nes, &crossed); bus_write(nes, address, cpu->a); cycles = 5; break;
    case 0x9d: address = address_absx(nes, &crossed); bus_write(nes, address, cpu->a); cycles = 5; break;

    /* Loads. */
    case 0xa0: cpu->y = cpu_fetch8(nes); cpu_set_nz(cpu, cpu->y); cycles = 2; break;
    case 0xa1: cpu->a = bus_read(nes, address_indx(nes)); cpu_set_nz(cpu, cpu->a); cycles = 6; break;
    case 0xa2: cpu->x = cpu_fetch8(nes); cpu_set_nz(cpu, cpu->x); cycles = 2; break;
    case 0xa4: cpu->y = bus_read(nes, address_zp(nes)); cpu_set_nz(cpu, cpu->y); cycles = 3; break;
    case 0xa5: cpu->a = bus_read(nes, address_zp(nes)); cpu_set_nz(cpu, cpu->a); cycles = 3; break;
    case 0xa6: cpu->x = bus_read(nes, address_zp(nes)); cpu_set_nz(cpu, cpu->x); cycles = 3; break;
    case 0xa9: cpu->a = cpu_fetch8(nes); cpu_set_nz(cpu, cpu->a); cycles = 2; break;
    case 0xac: cpu->y = bus_read(nes, address_abs(nes)); cpu_set_nz(cpu, cpu->y); cycles = 4; break;
    case 0xad: cpu->a = bus_read(nes, address_abs(nes)); cpu_set_nz(cpu, cpu->a); cycles = 4; break;
    case 0xae: cpu->x = bus_read(nes, address_abs(nes)); cpu_set_nz(cpu, cpu->x); cycles = 4; break;
    case 0xb1: address = address_indy(nes, &crossed); cpu->a = bus_read(nes, address); cpu_set_nz(cpu, cpu->a); cycles = 5 + crossed; break;
    case 0xb4: cpu->y = bus_read(nes, address_zpx(nes)); cpu_set_nz(cpu, cpu->y); cycles = 4; break;
    case 0xb5: cpu->a = bus_read(nes, address_zpx(nes)); cpu_set_nz(cpu, cpu->a); cycles = 4; break;
    case 0xb6: cpu->x = bus_read(nes, address_zpy(nes)); cpu_set_nz(cpu, cpu->x); cycles = 4; break;
    case 0xb9: address = address_absy(nes, &crossed); cpu->a = bus_read(nes, address); cpu_set_nz(cpu, cpu->a); cycles = 4 + crossed; break;
    case 0xbc: address = address_absx(nes, &crossed); cpu->y = bus_read(nes, address); cpu_set_nz(cpu, cpu->y); cycles = 4 + crossed; break;
    case 0xbd: address = address_absx(nes, &crossed); cpu->a = bus_read(nes, address); cpu_set_nz(cpu, cpu->a); cycles = 4 + crossed; break;
    case 0xbe: address = address_absy(nes, &crossed); cpu->x = bus_read(nes, address); cpu_set_nz(cpu, cpu->x); cycles = 4 + crossed; break;

    /* Compares. */
    case 0xc0: cpu_compare(cpu, cpu->y, cpu_fetch8(nes)); cycles = 2; break;
    case 0xc1: cpu_compare(cpu, cpu->a, bus_read(nes, address_indx(nes))); cycles = 6; break;
    case 0xc4: cpu_compare(cpu, cpu->y, bus_read(nes, address_zp(nes))); cycles = 3; break;
    case 0xc5: cpu_compare(cpu, cpu->a, bus_read(nes, address_zp(nes))); cycles = 3; break;
    case 0xc9: cpu_compare(cpu, cpu->a, cpu_fetch8(nes)); cycles = 2; break;
    case 0xcc: cpu_compare(cpu, cpu->y, bus_read(nes, address_abs(nes))); cycles = 4; break;
    case 0xcd: cpu_compare(cpu, cpu->a, bus_read(nes, address_abs(nes))); cycles = 4; break;
    case 0xd1: address = address_indy(nes, &crossed); cpu_compare(cpu, cpu->a, bus_read(nes, address)); cycles = 5 + crossed; break;
    case 0xd5: cpu_compare(cpu, cpu->a, bus_read(nes, address_zpx(nes))); cycles = 4; break;
    case 0xd9: address = address_absy(nes, &crossed); cpu_compare(cpu, cpu->a, bus_read(nes, address)); cycles = 4 + crossed; break;
    case 0xdd: address = address_absx(nes, &crossed); cpu_compare(cpu, cpu->a, bus_read(nes, address)); cycles = 4 + crossed; break;
    case 0xe0: cpu_compare(cpu, cpu->x, cpu_fetch8(nes)); cycles = 2; break;
    case 0xe4: cpu_compare(cpu, cpu->x, bus_read(nes, address_zp(nes))); cycles = 3; break;
    case 0xec: cpu_compare(cpu, cpu->x, bus_read(nes, address_abs(nes))); cycles = 4; break;

    /* INC/DEC memory. */
    case 0xc6: address = address_zp(nes); value = (uint8_t)(cpu_rmw_read(nes, address) - 1); bus_write(nes, address, value); cpu_set_nz(cpu, value); cycles = 5; break;
    case 0xce: address = address_abs(nes); value = (uint8_t)(cpu_rmw_read(nes, address) - 1); bus_write(nes, address, value); cpu_set_nz(cpu, value); cycles = 6; break;
    case 0xd6: address = address_zpx(nes); value = (uint8_t)(cpu_rmw_read(nes, address) - 1); bus_write(nes, address, value); cpu_set_nz(cpu, value); cycles = 6; break;
    case 0xde: address = address_absx(nes, &crossed); value = (uint8_t)(cpu_rmw_read(nes, address) - 1); bus_write(nes, address, value); cpu_set_nz(cpu, value); cycles = 7; break;
    case 0xe6: address = address_zp(nes); value = (uint8_t)(cpu_rmw_read(nes, address) + 1); bus_write(nes, address, value); cpu_set_nz(cpu, value); cycles = 5; break;
    case 0xee: address = address_abs(nes); value = (uint8_t)(cpu_rmw_read(nes, address) + 1); bus_write(nes, address, value); cpu_set_nz(cpu, value); cycles = 6; break;
    case 0xf6: address = address_zpx(nes); value = (uint8_t)(cpu_rmw_read(nes, address) + 1); bus_write(nes, address, value); cpu_set_nz(cpu, value); cycles = 6; break;
    case 0xfe: address = address_absx(nes, &crossed); value = (uint8_t)(cpu_rmw_read(nes, address) + 1); bus_write(nes, address, value); cpu_set_nz(cpu, value); cycles = 7; break;

    /* Register and stack operations. */
    case 0x08: cpu_push(nes, cpu->p | FLAG_B | FLAG_U); cycles = 3; break;
    case 0x28: cpu->p = (cpu_pull(nes) & (uint8_t)~FLAG_B) | FLAG_U; cycles = 4; break;
    case 0x48: cpu_push(nes, cpu->a); cycles = 3; break;
    case 0x68: cpu->a = cpu_pull(nes); cpu_set_nz(cpu, cpu->a); cycles = 4; break;
    case 0x88: --cpu->y; cpu_set_nz(cpu, cpu->y); cycles = 2; break;
    case 0x8a: cpu->a = cpu->x; cpu_set_nz(cpu, cpu->a); cycles = 2; break;
    case 0x98: cpu->a = cpu->y; cpu_set_nz(cpu, cpu->a); cycles = 2; break;
    case 0x9a: cpu->s = cpu->x; cycles = 2; break;
    case 0xa8: cpu->y = cpu->a; cpu_set_nz(cpu, cpu->y); cycles = 2; break;
    case 0xaa: cpu->x = cpu->a; cpu_set_nz(cpu, cpu->x); cycles = 2; break;
    case 0xba: cpu->x = cpu->s; cpu_set_nz(cpu, cpu->x); cycles = 2; break;
    case 0xc8: ++cpu->y; cpu_set_nz(cpu, cpu->y); cycles = 2; break;
    case 0xca: --cpu->x; cpu_set_nz(cpu, cpu->x); cycles = 2; break;
    case 0xe8: ++cpu->x; cpu_set_nz(cpu, cpu->x); cycles = 2; break;

    /* Flag operations. */
    case 0x18: cpu->p &= (uint8_t)~FLAG_C; cycles = 2; break;
    case 0x38: cpu->p |= FLAG_C; cycles = 2; break;
    case 0x58: cpu->p &= (uint8_t)~FLAG_I; cycles = 2; break;
    case 0x78: cpu->p |= FLAG_I; cycles = 2; break;
    case 0xb8: cpu->p &= (uint8_t)~FLAG_V; cycles = 2; break;
    case 0xd8: cpu->p &= (uint8_t)~FLAG_D; cycles = 2; break;
    case 0xf8: cpu->p |= FLAG_D; cycles = 2; break;

    /* Documented and common undocumented NOPs. */
    case 0xea: case 0x1a: case 0x3a: case 0x5a: case 0x7a: case 0xda: case 0xfa:
        cycles = 2;
        break;
    case 0x80: case 0x82: case 0x89: case 0xc2: case 0xe2:
        (void)cpu_fetch8(nes); cycles = 2; break;
    case 0x04: case 0x44: case 0x64:
        (void)bus_read(nes, address_zp(nes)); cycles = 3; break;
    case 0x14: case 0x34: case 0x54: case 0x74: case 0xd4: case 0xf4:
        (void)bus_read(nes, address_zpx(nes)); cycles = 4; break;
    case 0x0c:
        (void)bus_read(nes, address_abs(nes)); cycles = 4; break;
    case 0x1c: case 0x3c: case 0x5c: case 0x7c: case 0xdc: case 0xfc:
        address = address_absx(nes, &crossed); (void)bus_read(nes, address); cycles = 4 + crossed; break;

    /* Stable undocumented LAX/SAX operations. */
    case 0xa3: address = address_indx(nes); goto lax;
    case 0xa7: address = address_zp(nes); goto lax;
    case 0xaf: address = address_abs(nes); goto lax;
    case 0xb3: address = address_indy(nes, &crossed); goto lax;
    case 0xb7: address = address_zpy(nes); goto lax;
    case 0xbf: address = address_absy(nes, &crossed); goto lax;
    lax:
        cpu->a = cpu->x = bus_read(nes, address);
        cpu_set_nz(cpu, cpu->a);
        cycles = (opcode == 0xa3) ? 6 : (opcode == 0xa7) ? 3 : (opcode == 0xaf) ? 4 :
                 (opcode == 0xb3) ? 5 + crossed : (opcode == 0xb7) ? 4 : 4 + crossed;
        break;
    case 0x83: address = address_indx(nes); goto sax;
    case 0x87: address = address_zp(nes); goto sax;
    case 0x8f: address = address_abs(nes); goto sax;
    case 0x97: address = address_zpy(nes); goto sax;
    sax:
        bus_write(nes, address, cpu->a & cpu->x);
        cycles = opcode == 0x83 ? 6 : opcode == 0x8f ? 4 : 3;
        break;

    default:
        set_error(nes, "unsupported 6502 opcode $%02x at bank %u:$%04x (CPU cycle %llu)",
                  opcode, nes->mapper_bank, (unsigned)(cpu->pc - 1),
                  (unsigned long long)cpu->cycles);
        cpu->jammed = true;
        return 0;
    }
    return finish_step(nes, cycles);
}

#undef READ_OP
#undef WRITE_RMW

void nes_reset(Nes *nes)
{
    memset(&nes->cpu, 0, sizeof(nes->cpu));
    memset(&nes->ppu, 0, sizeof(nes->ppu));
    memset(nes->ram, 0, sizeof(nes->ram));
    memset(nes->nametable, 0, sizeof(nes->nametable));
    memset(nes->palette, 0, sizeof(nes->palette));
    memset(nes->oam, 0xff, sizeof(nes->oam));
    memset(nes->chr, 0, sizeof(nes->chr));
    memset(nes->framebuffer, 0, sizeof(nes->framebuffer));
    nes->mapper_bank = 0;
    nes->mapper_nt_page = 0;
    nes->controller_strobe = false;
    nes->controller_state[0] = nes->controller_state[1] = 0;
    nes->controller_shift[0] = nes->controller_shift[1] = 0;
    nes->ppu_ratio_accumulator = 0;
    nes->dma_stall = 0;
    nes->error[0] = '\0';
    nes->cpu.s = 0xfd;
    nes->cpu.p = FLAG_I | FLAG_U;
    nes->cpu.pc = cpu_read16(nes, 0xfffc);
    nes->cpu.cycles = 7;
    nes->ppu.scanline = 0;
    nes->ppu.dot = 0;
}

bool nes_run_frame(Nes *nes)
{
    nes->ppu.frame_ready = false;
    while (!nes->ppu.frame_ready) {
        unsigned cpu_cycles = cpu_step(nes);
        unsigned i;
        if (cpu_cycles == 0 || nes->cpu.jammed) {
            return false;
        }
        for (i = 0; i < cpu_cycles; ++i) {
            unsigned denominator = nes->pal ? 5 : 1;
            nes->ppu_ratio_accumulator += nes->pal ? 16 : 3;
            while (nes->ppu_ratio_accumulator >= denominator) {
                nes->ppu_ratio_accumulator -= denominator;
                ppu_tick(nes);
            }
        }
    }
    return true;
}

void nes_set_controller(Nes *nes, unsigned player, uint8_t buttons)
{
    if (player < 2) {
        nes->controller_state[player] = buttons;
        if (nes->controller_strobe) {
            nes->controller_shift[player] = buttons;
        }
    }
}

static uint64_t scene_hash_byte(uint64_t hash, uint8_t byte)
{
    hash ^= byte;
    return hash * UINT64_C(1099511628211);
}

static uint64_t scene_asset_key(Nes *nes, uint16_t pattern_address,
                                unsigned pattern_bytes, const ScenePalette *palette,
                                uint8_t kind)
{
    uint64_t hash = UINT64_C(1469598103934665603);
    unsigned i;
    hash = scene_hash_byte(hash, kind);
    for (i = 0; i < pattern_bytes; ++i) {
        hash = scene_hash_byte(hash, ppu_memory_read(nes, (uint16_t)(pattern_address + i)));
    }
    for (i = 0; i < 4; ++i) {
        hash = scene_hash_byte(hash, palette->nes_color[i]);
    }
    return hash;
}

void nes_capture_scene(Nes *nes, RenderScene *scene)
{
    NesPpu *ppu = &nes->ppu;
    unsigned base_x = ppu->t & 0x1f;
    unsigned base_y = (ppu->t >> 5) & 0x1f;
    unsigned row;
    unsigned column;
    unsigned sprite;

    memset(scene, 0, sizeof(*scene));
    scene->frame_number = ppu->frame_number;
    scene->native_width = NES_WIDTH;
    scene->native_height = NES_HEIGHT;

    for (row = 0; row < 31 && scene->tile_count < SCENE_MAX_TILES; ++row) {
        for (column = 0; column < 33 && scene->tile_count < SCENE_MAX_TILES; ++column) {
            SceneTile *output = &scene->tiles[scene->tile_count++];
            unsigned coarse_x = base_x + column;
            unsigned coarse_y = base_y + row;
            unsigned nt = (ppu->t >> 10) & 3;
            uint16_t tile_address;
            uint16_t attribute_address;
            uint16_t pattern_address;
            uint8_t attribute;
            unsigned shift;
            unsigned palette_number;
            unsigned i;

            nt ^= (coarse_x / 32) & 1;
            coarse_x &= 31;
            if (coarse_y >= 30) {
                coarse_y %= 30;
                nt ^= 2;
            }
            tile_address = (uint16_t)(0x2000 | (nt << 10) | (coarse_y << 5) | coarse_x);
            output->pattern_index = ppu_memory_read(nes, tile_address);
            attribute_address = (uint16_t)(0x23c0 | (tile_address & 0x0c00) |
                                           ((coarse_y >> 2) << 3) | (coarse_x >> 2));
            attribute = ppu_memory_read(nes, attribute_address);
            shift = ((coarse_y & 2) << 1) | (coarse_x & 2);
            palette_number = (attribute >> shift) & 3;
            output->palette_index = (uint8_t)palette_number;
            output->palette.nes_color[0] = ppu_memory_read(nes, 0x3f00) & 0x3f;
            for (i = 1; i < 4; ++i) {
                output->palette.nes_color[i] =
                    ppu_memory_read(nes, (uint16_t)(0x3f00 + palette_number * 4 + i)) & 0x3f;
            }
            output->x = (int16_t)((int)column * 8 - ppu->fine_x);
            output->y = (int16_t)((int)row * 8 - ((ppu->t >> 12) & 7));
            pattern_address = (uint16_t)(((ppu->ctrl & 0x10) != 0 ? 0x1000 : 0) +
                                         (uint16_t)output->pattern_index * 16);
            output->asset_key = scene_asset_key(nes, pattern_address, 16,
                                                 &output->palette, 0x42);
        }
    }

    for (sprite = 0; sprite < 64 && scene->sprite_count < SCENE_MAX_SPRITES; ++sprite) {
        SceneSprite *output = &scene->sprites[scene->sprite_count++];
        uint8_t attributes = nes->oam[sprite * 4 + 2];
        uint8_t tile = nes->oam[sprite * 4 + 1];
        unsigned palette_number = attributes & 3;
        unsigned i;
        uint16_t pattern_address;
        unsigned pattern_bytes;

        output->x = nes->oam[sprite * 4 + 3];
        output->y = (int16_t)((int)nes->oam[sprite * 4] + 1);
        output->pattern_index = tile;
        output->palette_index = (uint8_t)palette_number;
        output->width = 8;
        output->height = (ppu->ctrl & 0x20) != 0 ? 16 : 8;
        output->flip_x = (attributes >> 6) & 1;
        output->flip_y = (attributes >> 7) & 1;
        output->behind_background = (attributes >> 5) & 1;
        output->oam_index = (uint8_t)sprite;
        output->palette.nes_color[0] = ppu_memory_read(nes, 0x3f00) & 0x3f;
        for (i = 1; i < 4; ++i) {
            output->palette.nes_color[i] =
                ppu_memory_read(nes, (uint16_t)(0x3f10 + palette_number * 4 + i)) & 0x3f;
        }
        if (output->height == 16) {
            pattern_address = (uint16_t)((tile & 1) * 0x1000 + (tile & 0xfe) * 16);
            pattern_bytes = 32;
        } else {
            pattern_address = (uint16_t)(((ppu->ctrl & 0x08) != 0 ? 0x1000 : 0) +
                                         (uint16_t)tile * 16);
            pattern_bytes = 16;
        }
        output->asset_key = scene_asset_key(nes, pattern_address, pattern_bytes,
                                             &output->palette, 0x53);
    }
}

