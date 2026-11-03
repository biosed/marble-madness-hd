#!/usr/bin/env python3
"""Decode Marble Madness arcade course terrain from the assembled 68010 image.

This is a faithful re-implementation of the ROM's own level builder, not a
heuristic: every step below names the routine it mirrors.

    0x16EC6  level setup: header pointer, bank numbers, 0x40065A, row offsets
    0x18FD0  row-offset RLE -> RAM 0x400478 (one word per screen row)
    0x1A444  batch loop: clear buffer, rasterise patches, apply overrides,
             convert each vertex to a 16-bit code, pack 10-bit indices
    0x1AD54  rasterise one height patch into the vertex buffer
    0x2BC5C  slapstic side effects after each patch (selects the next bank)
    0x1AA38  four quadrant heights -> 16-bit code
    0x1ABD4  binary search of the code in the per-level sorted table
    0x1A9CC  pack 44 10-bit indices into playfield RAM
    0x1CABA  terrain sampler: 10-bit index -> code -> four quadrant heights
    0x1CC62  gradients and floor height

Grid terminology
----------------
Vertex (A, B): integer lattice point. A marble at fixed-point position (x, y)
lies in quad (A, B) = (x >> 19, y >> 19). The ROM stores vertices on a staggered
screen-aligned grid: row r = A + B - 0x15, column c = (r >> 1) + 0x15 - A.

Each vertex stores four independent heights, one per adjacent quad, so a quad's
four corners come from four different vertices and heights may be discontinuous
across any quad edge (this is how steps, drop-offs and holes are represented).

A height of 0 means "no floor at this corner". The floor plane uses triangles
split along the P00-P11 diagonal, exactly as 0x1CC62 does.

Run with --help. No ROM bytes are written to the project; outputs go wherever
--out points and should stay outside the repository.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import struct
import sys
from collections import Counter
from dataclasses import dataclass, field
from pathlib import Path

DEFAULT_IMAGE = os.environ.get("MARBLE_MADNESS_MAIN68K")

LEVEL_NAMES = ["practice", "beginner", "intermediate", "aerial", "silly", "ultimate"]

LEVEL_TABLE = 0x2BE00        # longs: level -> header
LOADER_BANK_TABLE = 0x24994  # bytes: bank during patch rasterisation (0x1A4DC)
PLAY_BANK_TABLE = 0x239A0    # words: bank during code lookup / gameplay (0x16EEC)
DIRECTION_TABLE = 0x1ECEA    # word pairs: raster directions (0x1AE6C)
STEP_TABLE = 0x1ED62         # words: code bits 7..11 -> step size (0x1CACA)
DELTA_INDEX_TABLE = 0x1EC28  # words: height delta -> step index (0x1AB40)
DYNAMIC_DEFAULTS = 0x1D370   # 0x42 words copied to RAM 0x40076E by 0x11AC2
ROW_OFFSET_TABLE_RAM = 0x400478

WINDOW_START = 0x80000
WINDOW_END = 0x82000         # slapstic window: 8 KB, 4 banks, file 0x80000+0x2000*n


def sext8(v: int) -> int:
    v &= 0xFF
    return v - 0x100 if v & 0x80 else v


def sext16(v: int) -> int:
    v &= 0xFFFF
    return v - 0x10000 if v & 0x8000 else v


def s32(v: int) -> int:
    v &= 0xFFFFFFFF
    return v - 0x100000000 if v & 0x80000000 else v


class UnresolvedDynamicTerrain(ValueError):
    """A sampled cell depends on a runtime-owned terrain table word."""


class Image:
    """CPU view of the image with the 103 slapstic's banked window."""

    def __init__(self, path: str | os.PathLike[str] | None):
        if path is None:
            raise ValueError(
                "assembled 68010 image path is required; pass --image or set "
                "MARBLE_MADNESS_MAIN68K"
            )
        source = Path(path)
        try:
            self.b = source.read_bytes()
        except OSError as error:
            raise ValueError(f"cannot read assembled 68010 image {source}: {error}") from error
        if len(self.b) < WINDOW_START + 4 * 0x2000:
            raise ValueError(
                f"assembled 68010 image {source} is too short: "
                f"{len(self.b)} bytes (need at least {WINDOW_START + 4 * 0x2000})"
            )
        self.sha256 = hashlib.sha256(self.b).hexdigest()

    def file_offset(self, addr: int, bank: int) -> int:
        if WINDOW_START <= addr < WINDOW_END:
            return WINDOW_START + bank * 0x2000 + (addr - WINDOW_START)
        return addr

    def u8(self, addr: int, bank: int = 0) -> int:
        return self.b[self.file_offset(addr, bank)]

    def u16(self, addr: int, bank: int = 0) -> int:
        o = self.file_offset(addr, bank)
        return (self.b[o] << 8) | self.b[o + 1]

    def s16(self, addr: int, bank: int = 0) -> int:
        return sext16(self.u16(addr, bank))

    def u32(self, addr: int, bank: int = 0) -> int:
        o = self.file_offset(addr, bank)
        return struct.unpack(">I", self.b[o:o + 4])[0]


class Slapstic103:
    """State machine for bank selection during patch rasterisation.

    Bank-select words are 0x40/0x50/0x60/0x70. Mask/value pairs below are the
    ones the game's own sequences exercise (0x2BC5C, 0x2FF40, 0x2FFB8).
    VERIFIED live: tests in verify_* compare the resulting pattern reads
    against MAME.
    """

    ENABLED, DISABLED, ALT2, ALT3, BIT1, BIT2 = range(6)

    def __init__(self, bank: int):
        self.bank = bank
        self.state = self.DISABLED
        self.alt_bank = 0

    def read(self, addr: int) -> None:
        w = (addr - 0x80000) >> 1
        if w == 0:
            self.state = self.ENABLED
            return
        st = self.state
        if st == self.ENABLED:
            if (w & 0x3FF0) == 0x34C0:
                self.state = self.BIT1
            elif w == 0x3D14:
                self.state = self.ALT2
            elif w in (0x40, 0x50, 0x60, 0x70):
                self.bank = (w - 0x40) >> 4
                self.state = self.DISABLED
        elif st == self.ALT2:
            if (w & 0x3FFC) == 0x3D24:
                self.alt_bank = w & 3
                self.state = self.ALT3
            else:
                self.state = self.ENABLED
        elif st == self.ALT3:
            if (w & 0x3FCF) == 0x0040:
                self.bank = self.alt_bank
                self.state = self.DISABLED
        elif st == self.BIT1:
            if w in (0x40, 0x50, 0x60, 0x70):
                self.state = self.BIT2
        # BIT2 onward only changes the bank through a sequence the patch code
        # never completes; a later reset returns to ENABLED.

    def select(self, bank: int) -> None:
        """0x2FFB8: reset then a plain bank select."""
        self.read(0x80000)
        self.read(0x80080 + bank * 0x20)

    def after_patch(self, flags: int) -> None:
        """0x2BC5C: side effects after each patch record."""
        self.read(0x80000)
        if flags & 1:
            self.read(0x86984)
        if flags & 2:
            self.read(0x80000)
        if flags & 0x10:
            self.read(0x87A28)
            self.read(0x87A48 + ((flags & 0xC) >> 2) * 2)
        if flags & 0x80:
            self.read(0x80000)
        self.read(0x80080 + (flags & 0x60))


@dataclass
class Header:
    addr: int
    corner_table: int       # +0x00
    tile_row_offsets: int   # +0x04
    terrain_stream: int     # +0x08
    row_offset_rle: int     # +0x0C
    word10: int             # +0x10
    word12: int             # +0x12
    word14: int             # +0x14
    word16: int             # +0x16
    row_count: int          # +0x18
    patch_count: int        # +0x1A
    patches: int            # +0x1C
    patterns: int           # +0x20
    code_table_len: int     # +0x24
    code_table: int         # +0x26
    tile_row_hibytes: int   # +0x2A


@dataclass
class Level:
    index: int
    name: str
    header: Header
    loader_bank: int
    play_bank: int
    row_offsets: list[int]
    # staggered storage, indexed [r][c]
    indices: list[list[int]] = field(default_factory=list)   # 10-bit
    codes: list[list[int]] = field(default_factory=list)     # 16-bit
    raw: list[list[list[int]]] = field(default_factory=list) # buffer w0..w3
    outs: list[list[list[int | None]]] = field(default_factory=list)  # sampler order
    bank_log: list[tuple[int, int, int, int]] = field(default_factory=list)
    warnings: list[str] = field(default_factory=list)
    dynamic: dict[int, int] = field(default_factory=dict)
    dynamic_source: str = "unresolved_until_runtime_owner"
    unresolved_dynamic_indices: set[int] = field(default_factory=set)
    img: object = None

    # -- coordinate transforms -------------------------------------------------
    @staticmethod
    def vertex_to_rc(a: int, b: int) -> tuple[int, int]:
        r = a + b - 0x15
        return r, (r >> 1) + 0x15 - a

    @staticmethod
    def rc_to_vertex(r: int, c: int) -> tuple[int, int]:
        a = (r >> 1) + 0x15 - c
        return a, r + 0x15 - a

    def vertex_out(self, a: int, b: int) -> list[int | None]:
        """Sampler outputs at vertex (a, b): quadrants [-A+B, +A+B, +A-B, -A-B]."""
        r, c = self.vertex_to_rc(a, b)
        if r < 0 or r >= len(self.outs) or c < 0 or c >= 0x16 - (r & 1):
            return [0, 0, 0, 0]
        return self.outs[r][c]

    def vertex_dynamic_word_index(self, a: int, b: int) -> int | None:
        """Direct runtime-table word selected by an encoded vertex, if any."""
        r, c = self.vertex_to_rc(a, b)
        if r < 0 or r >= len(self.codes) or c < 0 or c >= 0x16 - (r & 1):
            return None
        code = self.codes[r][c]
        return (code & 0x7FE) // 2 if 0x800 <= code < 0x1000 else None

    def quad(self, a: int, b: int) -> tuple[int | None, int | None, int | None, int | None]:
        """Corners (P00, P10, P11, P01) of quad (a, b), P_xy with x along +A."""
        return (
            self.vertex_out(a, b)[1],
            self.vertex_out(a + 1, b)[0],
            self.vertex_out(a + 1, b + 1)[3],
            self.vertex_out(a, b + 1)[2],
        )

    def quad_dynamic_word_indices(
        self, a: int, b: int
    ) -> tuple[int | None, int | None, int | None, int | None]:
        """Direct runtime-word owners for physical corners P00,P10,P11,P01."""
        return (
            self.vertex_dynamic_word_index(a, b),
            self.vertex_dynamic_word_index(a + 1, b),
            self.vertex_dynamic_word_index(a + 1, b + 1),
            self.vertex_dynamic_word_index(a, b + 1),
        )

    def floor(self, x_long: int, y_long: int) -> int:
        """Floor Z (16.16) at player position longs, as 0x1BB50 + 0x1CC62 do."""
        xh = sext16(x_long >> 16)
        yh = sext16(y_long >> 16)
        return self.floor_from_words(xh, yh)

    def floor_from_words(self, xh: int, yh: int) -> int:
        fa = xh & 7
        fb = yh & 7
        a = xh >> 3
        b = yh >> 3
        p00, p10, p11, p01 = self.quad(a, b)
        if None in (p00, p10, p11, p01):
            raise UnresolvedDynamicTerrain(
                f"floor at cell ({a},{b}) depends on unresolved runtime terrain"
            )
        assert p00 is not None and p10 is not None and p11 is not None and p01 is not None
        if fb >= fa:  # 0x4006A2 == 1
            ga = sext16(p11 - p01)
            gb = sext16(p01 - p00)
        else:
            ga = sext16(p10 - p00)
            gb = sext16(p11 - p10)
        t = s32(gb * fb + ga * fa)
        return s32((sext16(p00) << 16) + s32(t << 13))


def read_header(img: Image, level: int, bank: int) -> Header:
    h = img.u32(LEVEL_TABLE + 4 * level)
    return Header(
        addr=h,
        corner_table=img.u32(h),
        tile_row_offsets=img.u32(h + 4),
        terrain_stream=img.u32(h + 8),
        row_offset_rle=img.u32(h + 0xC),
        word10=img.u16(h + 0x10),
        word12=img.u16(h + 0x12),
        word14=img.u16(h + 0x14),
        word16=img.u16(h + 0x16),
        row_count=img.u16(h + 0x18),
        patch_count=img.u16(h + 0x1A),
        patches=img.u32(h + 0x1C),
        patterns=img.u32(h + 0x20),
        code_table_len=img.u16(h + 0x24),
        code_table=img.u32(h + 0x26),
        tile_row_hibytes=img.u32(h + 0x2A),
    )


def read_row_offsets(img: Image, hdr: Header, bank: int) -> list[int]:
    """0x18FD0: (count, value) pairs terminated by count == 0."""
    out: list[int] = []
    p = hdr.row_offset_rle
    while True:
        count = img.u16(p, bank)
        if count == 0:
            break
        value = img.u16(p + 2, bank)
        out.extend([value] * count)
        p += 4
    return out


def rasterise_patch(img, lvl, sl, rec_addr, stream_bank, batch, rows, enabled, buf):
    """0x1AD54. Returns nothing; updates `buf` and the slapstic state."""
    hdr = lvl.header
    b = [img.u8(rec_addr + i, stream_bank) for i in range(8)]
    a0 = sext8(b[0])
    b0 = b[1]
    a1 = sext8(b[2]) + a0 - 1
    b1 = b[3] + b0 - 1
    flags = 0
    if not (b[0] & 1):
        flags |= 1
    if (b[3] + sext8(b[2])) & 4:
        flags |= 2
    height = sext16((b[4] << 8) | b[5])
    if b[5] & 2:
        flags |= (height & 0xC) + 0x10
    d1 = sext8(b[6])
    if d1 & 0x80:
        flags |= 0x80
    flags |= d1 & 0x60

    if enabled:
        pat_index = d1 & 0x1F
        d3 = b[7]
        flip = bool(d3 & 8)
        d3 &= 7
        pat_start = img.u32(hdr.patterns + pat_index * 4)
        dir_a = img.s16(DIRECTION_TABLE + d3 * 4)
        dir_b = img.s16(DIRECTION_TABLE + d3 * 4 + 2)
        if dir_a < 0:
            start_a, end_a = a1, a0 - 1
        else:
            start_a, end_a = a0, a1 + 1
        if dir_b < 0:
            start_b, end_b = b1, b0 - 1
        else:
            start_b, end_b = b0, b1 + 1
        d5 = batch + 0x15
        d4 = (batch >> 1) + 0x15
        pat = pat_start
        bank = sl.bank

        def body(a3, d6, pat):
            r = d6 + a3 - d5
            ok = 0 <= r < rows
            if ok:
                c = (r >> 1) + (d4 - a3)
                ok = 0 <= c < 0x16 - (r & 1)
            if ok:
                pv = sext8(img.u8(pat, bank))
                h = sext16(height - pv if flip else height + pv)
                w = buf[r][c]
                if a3 == a0:
                    if d6 == b0:
                        w[2] = h
                    elif d6 != b1:
                        w[2] = h
                        w[3] = h
                    else:
                        w[3] = h
                elif a3 != a1:
                    if d6 == b0:
                        w[1] = h
                        w[2] = h
                    elif d6 != b1:
                        w[0] = w[1] = w[2] = w[3] = h
                    else:
                        w[0] = h
                        w[3] = h
                else:
                    if d6 == b0:
                        w[1] = h
                    elif d6 != b1:
                        w[0] = h
                        w[1] = h
                    else:
                        w[0] = h
            pat += 1
            if img.u8(pat, bank) == 0x80:
                pat = pat_start
            return pat

        if d3 < 4:
            d6 = start_b
            while d6 != end_b:
                a3 = start_a
                while a3 != end_a:
                    pat = body(a3, d6, pat)
                    a3 += dir_a
                d6 += dir_b
        else:
            a3 = start_a
            while a3 != end_a:
                d6 = start_b
                while d6 != end_b:
                    pat = body(a3, d6, pat)
                    d6 += dir_b
                a3 += dir_a
    lvl.bank_log.append((batch, rec_addr, sl.bank, flags))
    sl.after_patch(flags)


def code_from_vertex(img, lvl, w, row_offset, step_cache) -> int:
    """0x1AA38 body: returns the 16-bit code for one vertex."""
    a3, a4, a5, a6 = (x & 0xFFFF for x in w)
    d7 = row_offset
    sa3 = sext16(a3)
    # direct code (the override stream writes these into w[0])
    if a3 != 0 and sa3 < 0x1000:
        return a3
    d4 = sext16(d7 - 0x40)
    d5 = sext16(d7 + 0x40)

    def in_range(v):
        return v == 0 or (d4 <= sext16(v) < d5)

    fallback = not all(in_range(v) for v in (a3, a4, a5, a6))
    if not fallback:
        if a3 == a4 == a5 == a6:
            if a3 == 0:
                return 0
            return (a3 - d7 + 0xF040) & 0xFFFF
        # two-level step form: every corner must be one of two heights
        hi1 = a3
        if hi1 != a4:
            hi2 = a4
        elif hi1 != a5:
            hi2 = a5
        elif hi1 != a6:
            hi2 = a6
        else:
            hi2 = None
        # 0x1AAF8..0x1AB08
        ok = (hi1 == a5 or hi2 == a5) and (hi1 == a6 or hi2 == a6)
        if not ok:
            fallback = True
        else:
            if sext16(hi1) > sext16(hi2):
                top = hi1
                diff = 0x1000 if hi2 == 0 else (hi1 - hi2) & 0xFFFF
            else:
                top = hi2
                diff = 0x1000 if hi1 == 0 else (hi2 - hi1) & 0xFFFF
            if diff == 0x1000:
                idx = 0x1F
            elif sext16(diff) > 0x60:
                fallback = True
                idx = -1
            else:
                idx = img.s16(DELTA_INDEX_TABLE + 2 * diff)
                if idx < 0:
                    fallback = True
            if not fallback:
                code = (top - d7 + 0x40 + (idx << 7)) & 0xFFFF
                if a4 == top:
                    code = (code + 0x1000) & 0xFFFF
                if a5 == top:
                    code = (code + 0x2000) & 0xFFFF
                if a6 == top:
                    code = (code + 0x4000) & 0xFFFF
                if a3 == top:
                    code = (code + 0x8000) & 0xFFFF
                return code
    # 0x1AB7C: exact four-byte key looked up in the per-level corner table
    d1 = (0x80 - d7) & 0xFFFF
    k4 = (a4 + d1) & 0xFFFF if a4 else 0
    k5 = (a5 + d1) & 0xFFFF if a5 else 0
    k6 = (a6 + d1) & 0xFFFF if a6 else 0
    k3 = (a3 + d1) & 0xFFFF if a3 else 0
    hi = ((k4 << 8) + k5) & 0xFFFF
    lo = ((k6 << 8) + k3) & 0xFFFF
    key = (hi << 16) | lo
    tbl = step_cache["corner_entries"]
    off = tbl.get(key)
    if off is None:
        lvl.warnings.append(
            f"corner key {key:08X} not in table (w={a3:04X},{a4:04X},{a5:04X},{a6:04X} d7={d7:04X})"
        )
        off = step_cache["corner_end"]
    return off & 0xFFFF


def build_level(img: Image, level: int) -> Level:
    loader_bank = img.u8(LOADER_BANK_TABLE + level)
    play_bank = img.u16(PLAY_BANK_TABLE + 2 * level)
    hdr = read_header(img, level, play_bank)
    row_offsets = read_row_offsets(img, hdr, play_bank)
    lvl = Level(level, LEVEL_NAMES[level], hdr, loader_bank, play_bank, row_offsets)
    lvl.img = img

    # per-level tables, read through the gameplay bank
    entries: dict[int, int] = {}
    p = hdr.corner_table
    # 0x1ABA8: first entry at +0 is compared to -1 then entries from +4 are keys
    off = 0
    while True:
        v = img.u32(p + off, play_bank)
        if v == 0xFFFFFFFF:
            break
        off += 4
        k = img.u32(p + off, play_bank)
        entries.setdefault(k, off)
    cache = {"corner_entries": entries, "corner_end": off + 4}

    # code table: sorted words, index = position
    code_table = [
        img.u16(hdr.code_table + 2 * i, play_bank) for i in range(hdr.code_table_len)
    ]
    code_index: dict[int, int] = {}
    for i, c in enumerate(code_table):
        code_index.setdefault(c, i)

    # 0x11AC2 explicitly copies these 66 ROM words for Intermediate. Other
    # levels' indirect words are owned by runtime objects/animations. Do not
    # turn a missing capture into height zero: Ultimate alone references 112
    # distinct words, so the old fixed 66-word placeholder silently invented
    # geometry.
    if level == 2:
        lvl.dynamic = {
            i * 2: img.u16(DYNAMIC_DEFAULTS + i * 2) for i in range(0x42)
        }
        lvl.dynamic_source = "rom_copy_at_0x11AC2_66_words"

    rows_total = hdr.row_count
    lvl.indices = [[0] * 0x16 for _ in range(rows_total)]
    lvl.codes = [[0] * 0x16 for _ in range(rows_total)]
    lvl.raw = [[[0, 0, 0, 0] for _ in range(0x16)] for _ in range(rows_total)]

    stream = hdr.terrain_stream
    batch = -0x18
    last = False
    sl = Slapstic103(loader_bank)
    while not last:
        batch += 0x18
        rows = 0x18
        if batch > rows_total - 0x18:
            rows = rows_total - batch
        buf = [[[0, 0, 0, 0] for _ in range(0x16)] for _ in range(0x18)]
        sl.select(loader_bank)
        mask = 0
        rec = hdr.patches
        for i in range(hdr.patch_count):
            if (i & 0xF) == 0:
                mask = img.u16(stream, sl.bank)
                stream += 2
            bit = (mask >> (i & 0xF)) & 1
            rasterise_patch(img, lvl, sl, rec, sl.bank, batch, rows, bit, buf)
            rec += 8
        # override stream
        while True:
            key = img.u16(stream, sl.bank)
            stream += 2
            if (key & 0xFFFE) == 0xFFFE:
                last = key == 0xFFFF
                break
            rr = (key >> 8) & 0xFF
            cc = key & 0xFF
            val = img.u16(stream, sl.bank)
            stream += 2
            # address arithmetic of 0x1A56A..0x1A5A2 (may spill between rows)
            n = rr * 0x16 + cc
            buf[n // 0x16][n % 0x16][0] = val
        sl.select(play_bank)

        for k in range(max(rows, 0)):
            r = batch + k
            row_off = row_offsets[r] if r < len(row_offsets) else 0
            parity = k & 1
            for c in range(0x16):
                if c == 0x15 and parity:
                    lvl.indices[r][c] = 0
                    lvl.codes[r][c] = code_table[0] if code_table else 0
                    continue
                w = buf[k][c]
                lvl.raw[r][c] = list(w)
                code = code_from_vertex(img, lvl, w, row_off, cache)
                idx = code_index.get(code)
                if idx is None:
                    lvl.warnings.append(
                        f"code {code:04X} at r={r} c={c} missing from code table"
                    )
                    idx = 0
                lvl.indices[r][c] = idx
                lvl.codes[r][c] = code_table[idx]

    # 0x1CABA for every vertex
    lvl.outs = [[[0, 0, 0, 0] for _ in range(0x16)] for _ in range(rows_total)]
    for r in range(rows_total):
        row_off = row_offsets[r] if r < len(row_offsets) else 0
        for c in range(0x16 - (r & 1)):
            lvl.outs[r][c] = sampler_outputs(img, lvl, lvl.codes[r][c], row_off, cache)
    return lvl


def sampler_outputs(img, lvl, code, row_off, cache) -> list[int | None]:
    """0x1CB64..0x1CC44, preserving uncaptured runtime words as unresolved."""
    hdr = lvl.header
    guard = 0
    while 0x800 <= code < 0x1000:
        index = code & 0x7FE
        if index not in lvl.dynamic:
            lvl.unresolved_dynamic_indices.add(index)
            return [None, None, None, None]
        code = lvl.dynamic[index]
        guard += 1
        if guard > 8:
            lvl.warnings.append(f"indirect code loop from dynamic word {index // 2}")
            return [None, None, None, None]
    if code < 0x800:
        if code == 0:
            return [0, 0, 0, 0]
        p = hdr.corner_table + code
        base = sext16(row_off - 0x80)
        out = []
        for i in range(4):
            v = img.u8(p + i, lvl.play_bank)
            out.append(0 if v == 0 else sext16(v + base))
        return out
    if code >= 0xF000:
        h = sext16((code & 0x7F) - 0x40 + row_off)
        return [h, h, h, h]
    hi = sext16((code & 0x7F) - 0x40 + row_off)
    step = img.u16(STEP_TABLE + ((code >> 6) & 0x3E))
    lo = 0 if step == 0x1000 else sext16(hi - step)
    return [
        hi if code & 0x1000 else lo,
        hi if code & 0x2000 else lo,
        hi if code & 0x4000 else lo,
        hi if code & 0x8000 else lo,
    ]


def set_dynamic_words(
    img: Image,
    lvl: Level,
    words: list[int],
    source: str = "runtime_capture",
) -> None:
    """Replace the runtime-owned table and recompute every indirect vertex."""
    lvl.dynamic = {2 * i: word & 0xFFFF for i, word in enumerate(words)}
    lvl.dynamic_source = source
    lvl.unresolved_dynamic_indices.clear()
    for r in range(len(lvl.outs)):
        row_off = lvl.row_offsets[r] if r < len(lvl.row_offsets) else 0
        for c in range(0x16 - (r & 1)):
            if 0x800 <= lvl.codes[r][c] < 0x1000:
                lvl.outs[r][c] = sampler_outputs(
                    img, lvl, lvl.codes[r][c], row_off, None
                )


def referenced_dynamic_word_indices(lvl: Level) -> list[int]:
    """Direct RAM word indices selected by encoded indirect vertex codes."""
    return sorted(
        {
            (lvl.codes[r][c] & 0x7FE) // 2
            for r in range(len(lvl.codes))
            for c in range(0x16 - (r & 1))
            if 0x800 <= lvl.codes[r][c] < 0x1000
        }
    )


OBJECT_LIST_TABLE = 0x1DEC0  # longs: level -> six-byte window/script records (0x12DFA)
REGION_TABLE = 0x1EB16       # longs: level -> six-byte crossing lines (0x1365C)

# Marble-centre collision boxes in position words (8 per cell), relative to the
# object's position, from the handlers reached through jump table 0x29DB4:
#   tag: (dx_min, dx_max, dy_min, dy_max), all exclusive.
BAR_BOXES = {
    0x1A: (0, 12, -0x20, 8),    # 0x2A004  along Y, marble on +X side
    0x1B: (-0x20, 8, 0, 12),    # 0x29FA4  along X, marble on +Y side
    0x1C: (-0x20, 8, -4, 8),    # 0x2A0C6  along X, both sides
    0x1D: (-4, 8, -0x20, 8),    # 0x2A064  along Y, both sides
    0x1E: (-0x5E, 0xC, 0, 0xE), # 0x2A182  long, along X, marble on +Y side
    0x1F: (0, 0xE, -0x54, 0xC), # 0x2A124  long, along Y, marble on +X side
}


def level_objects(img: Image, level: int) -> list[dict]:
    """Static object list (0x12DFA) and each script's spawn opcode (0x128FC)."""
    p = img.u32(OBJECT_LIST_TABLE + 4 * level)
    out = []
    while img.u8(p) != 0xFF:
        lo, hi = sext8(img.u8(p)), sext8(img.u8(p + 1))
        script = img.u32(p + 2)
        rec = {"window": [lo, hi], "script": script, "list_addr": p}
        if script and img.u16(script) == 0:
            rec.update(
                x=img.s16(script + 2),
                y=img.s16(script + 4),
                z=img.s16(script + 6),
                mode=img.u16(script + 8) & 0xFF,
                tag=img.u16(script + 10) & 0xFF,
            )
        out.append(rec)
        p += 6
    return out


def proxy_walls(lvl_or_img, level: int | None = None) -> list[tuple]:
    """Bar proxies as (x0, y0, x1, y1, z, tag, script) segments in cells.

    The segment is the object's line, from the box extents less the one-cell
    end margins; the visual centreline in the course art is inferred.
    """
    if level is None:
        lvl = lvl_or_img
        img = lvl.img
        level = lvl.index
    else:
        img = lvl_or_img
        lvl = None
    out = []
    for o in level_objects(img, level):
        tag = o.get("tag")
        if tag not in BAR_BOXES:
            continue
        x, y = o["x"], o["y"]
        dx0, dx1, dy0, dy1 = BAR_BOXES[tag]
        # The rail art runs the full box length up to the object's own cell
        # corner; the box extends a further 1 to 1.5 cells past that corner.
        if tag in (0x1B, 0x1C, 0x1E):
            seg = (x + dx0 / 8, y, x, y)
        else:
            seg = (x, y + dy0 / 8, x, y)
        z = 0x4000
        if lvl is not None:
            # base height: floor on the side of the rail the marble rolls on,
            # sampled along the rail. Bars have no height data of their own.
            hs = []
            for t in (0.25, 0.5, 0.75):
                sx = seg[0] + (seg[2] - seg[0]) * t
                sy = seg[1] + (seg[3] - seg[1]) * t
                for da, db in ((-1, -1), (0, -1), (-1, 0), (0, 0)):
                    q = lvl.quad(int(sx) + da, int(sy) + db)
                    if all(q):
                        hs.append(max(q))
            z = max(hs) if hs else 0x4000
        out.append((seg[0], seg[1], seg[2], seg[3], z, tag, o["script"]))
    return out


def region_lines(img: Image, level: int) -> list[dict]:
    """0x1365C: cell lines whose crossing sets region +0x1B; 0xFF means finish."""
    p = img.u32(REGION_TABLE + 4 * level)
    out = []
    while True:
        r = [img.u8(p + i) for i in range(6)]
        r0, r1, r2 = sext8(r[0]), sext8(r[1]), sext8(r[2])
        if r[3] == 0xFF and r[4] == 0xFF:
            break
        if r0 < 0:
            seg = {"axis": "y", "y": abs(r1), "x0": abs(r0), "x1": r2}
        else:
            seg = {"axis": "x", "x": r0, "y0": abs(r1), "y1": r2}
        seg.update(low=r[3], high=r[4], addr=p)
        out.append(seg)
        p += 6
    return out


def in_screen_band(a: int, b: int) -> bool:
    """0x122D4 player-centre band hypothesis, exported only as metadata."""
    return any(4 <= yw - xw + 0x88 <= 0x11C
               for xw in (a * 8, a * 8 + 8) for yw in (b * 8, b * 8 + 8))


def packed_row_pair(lvl: Level, r_even: int) -> bytes:
    """0x1A9CC: pack one even+odd row pair of 10-bit indices (54 bytes)."""
    vals = []
    for r in (r_even, r_even + 1):
        for c in range(0x16):
            v = lvl.indices[r][c] if r < len(lvl.indices) else 0
            vals.append(v)
    bits = 0
    for v in vals:
        bits = (bits << 10) | (v & 0x3FF)
    total = 440
    # the routine stores 54 bytes: 432 bits
    bits >>= total - 432
    return bits.to_bytes(54, "big")


def grid_extent(lvl: Level) -> tuple[int, int, int, int]:
    cells = [(a, b) for a, b, _, _ in cell_domain(lvl)]
    if not cells:
        raise ValueError(f"level {lvl.index} has an empty encoded cell domain")
    return (
        min(a for a, _ in cells),
        min(b for _, b in cells),
        max(a for a, _ in cells),
        max(b for _, b in cells),
    )


def cell_domain(lvl: Level):
    """Every physical cell anchored by an encoded staggered-grid vertex."""
    for r in range(len(lvl.codes)):
        for c in range(0x16 - (r & 1)):
            a, b = Level.rc_to_vertex(r, c)
            yield a, b, r, c


COLLISION_TRIANGLE_MASK = 0b11


def visible_top_candidate_mask(
    q: tuple[int | None, int | None, int | None, int | None],
) -> int:
    """Conservative top candidate mask; not a reconstruction of the renderer."""
    mask = 0
    for bit, corners in enumerate(((0, 1, 2), (0, 2, 3))):
        if all(q[index] is not None and q[index] != 0 for index in corners):
            mask |= 1 << bit
    return mask


def physical_state(q: tuple[int | None, int | None, int | None, int | None]) -> str:
    if any(value is None for value in q):
        return "unresolved_dynamic"
    if all(value == 0 for value in q):
        return "all_zero"
    if any(value == 0 for value in q):
        return "mixed_zero"
    return "nonzero"


def quad_grid(lvl: Level):
    """Yield the full physical domain, including zero and unresolved quads."""
    for a, b, r, c in cell_domain(lvl):
        yield (a, b), lvl.quad(a, b), lvl.codes[r][c]


def summarise(lvl: Level) -> dict:
    h = lvl.header
    amin, bmin, amax, bmax = grid_extent(lvl)
    quads = list(quad_grid(lvl))
    states = Counter(physical_state(q) for _, q, _ in quads)
    heights = [
        value
        for _, q, _ in quads
        for value in q
        if value is not None and value != 0
    ]
    kinds = Counter()
    for r in range(len(lvl.codes)):
        for c in range(0x16 - (r & 1)):
            code = lvl.codes[r][c]
            if code == 0:
                kinds["void"] += 1
            elif code < 0x800:
                kinds["corner_table"] += 1
            elif code < 0x1000:
                kinds["dynamic"] += 1
            elif code < 0xF000:
                kinds["two_level"] += 1
            else:
                kinds["flat"] += 1
    return {
        "level": lvl.index,
        "name": lvl.name,
        "header": f"{h.addr:06X}",
        "row_count": h.row_count,
        "patches": h.patch_count,
        "cell_extent": [amin, bmin, amax, bmax],
        "physical_cells": len(quads),
        "physical_states": dict(sorted(states.items())),
        "height_min": min(heights) if heights else None,
        "height_max": max(heights) if heights else None,
        "code_kinds": dict(kinds),
        "dynamic_source": lvl.dynamic_source,
        "unresolved_dynamic_word_indices": [
            index // 2 for index in sorted(lvl.unresolved_dynamic_indices)
        ],
        "warnings": len(lvl.warnings),
    }


def canonical_sha256(value) -> str:
    encoded = json.dumps(
        value, ensure_ascii=True, separators=(",", ":"), sort_keys=True
    ).encode("ascii")
    return hashlib.sha256(encoded).hexdigest()


def compact_integer_ranges(values) -> list[list[int]]:
    ordered = sorted(set(values))
    ranges: list[list[int]] = []
    for value in ordered:
        if not ranges or value != ranges[-1][1] + 1:
            ranges.append([value, value])
        else:
            ranges[-1][1] = value
    return ranges


def level_manifest(lvl: Level) -> dict:
    source = []
    corners = []
    collision = []
    render = []
    dynamic_bindings = []
    states = Counter()
    for a, b, r, c in cell_domain(lvl):
        q = lvl.quad(a, b)
        source.append([r, c, lvl.indices[r][c], lvl.codes[r][c]])
        corners.append([a, b, list(q)])
        collision.append([a, b, COLLISION_TRIANGLE_MASK])
        render.append([a, b, visible_top_candidate_mask(q)])
        dynamic_bindings.append([a, b, list(lvl.quad_dynamic_word_indices(a, b))])
        states[physical_state(q)] += 1
    referenced = referenced_dynamic_word_indices(lvl)
    unresolved = [index // 2 for index in sorted(lvl.unresolved_dynamic_indices)]
    return {
        "level": lvl.index,
        "name": lvl.name,
        "cell_count": len(corners),
        "physical_states": dict(sorted(states.items())),
        "dynamic": {
            "source": lvl.dynamic_source,
            "known_word_count": len(lvl.dynamic),
            "referenced_word_count": len(referenced),
            "referenced_word_ranges_inclusive": compact_integer_ranges(referenced),
            "unresolved_word_count": len(unresolved),
            "unresolved_word_ranges_inclusive": compact_integer_ranges(unresolved),
        },
        "hashes": {
            "source_vertex_codes_sha256": canonical_sha256(source),
            "physical_corners_sha256": canonical_sha256(corners),
            "collision_masks_sha256": canonical_sha256(collision),
            "dynamic_corner_bindings_sha256": canonical_sha256(dynamic_bindings),
            "render_candidate_masks_sha256": canonical_sha256(render),
        },
    }


def level_document(img: Image, lvl: Level) -> dict:
    cells = []
    for (a, b), q, code in quad_grid(lvl):
        cells.append(
            {
                "a": a,
                "b": b,
                "dynamic_corner_word_indices": list(
                    lvl.quad_dynamic_word_indices(a, b)
                ),
                "physical_corners": list(q),
                "physical_state": physical_state(q),
                "source_code": code,
                "collision_triangle_mask": COLLISION_TRIANGLE_MASK,
                "visible_top_candidate_mask": visible_top_candidate_mask(q),
                "in_player_confinement_band_hypothesis": in_screen_band(a, b),
            }
        )
    referenced = referenced_dynamic_word_indices(lvl)
    return {
        "format": "arcade-terrain-physical-domain-v2",
        "level": lvl.index,
        "name": lvl.name,
        "source_image_sha256": img.sha256,
        "header_addr": lvl.header.addr,
        "row_count": lvl.header.row_count,
        "row_offsets": lvl.row_offsets,
        "start_cell": [lvl.header.word14 >> 8, lvl.header.word14 & 0xFF],
        "start_cell_p2": [lvl.header.word16 >> 8, lvl.header.word16 & 0xFF],
        "objects": level_objects(img, lvl.index),
        "region_lines": region_lines(img, lvl.index),
        "dynamic": {
            "source": lvl.dynamic_source,
            "known_word_count": len(lvl.dynamic),
            "referenced_word_indices": referenced,
            "unresolved_word_indices": [
                index // 2 for index in sorted(lvl.unresolved_dynamic_indices)
            ],
        },
        "transform": {
            "cell_from_position": "a = x_long >> 19, b = y_long >> 19",
            "floor_long_from_height": "height << 16 plus triangle interpolation",
            "void_sentinel": "corner value 0 (retained in physical domain)",
            "corner_order": "P00,P10,P11,P01 (first index +x/A, second +y/B)",
            "triangles": "split P00-P11; fb>=fa uses P00,P11,P01",
        },
        "metadata_hypotheses": {
            "world_scale": "not selected; decoder units are exported unchanged",
            "player_confinement_band": {
                "source_routine": "0x122D4",
                "meaning": "player-centre behavior, not a geometry/render filter",
            },
            "bar_collision_proxies": {
                "status": "inferred, non-authoritative",
                "segments": proxy_walls(lvl),
            },
            "visible_top_candidate_mask": (
                "candidate only: a triangle is marked when its three decoded "
                "corners are resolved and nonzero; this is not renderer proof"
            ),
        },
        "cells": cells,
    }


def parse_levels(value: str) -> list[int]:
    try:
        levels = [int(part.strip()) for part in value.split(",") if part.strip()]
    except ValueError as error:
        raise argparse.ArgumentTypeError("levels must be comma-separated integers") from error
    if not levels:
        raise argparse.ArgumentTypeError("at least one level is required")
    bad = [level for level in levels if level < 0 or level >= len(LEVEL_NAMES)]
    if bad:
        raise argparse.ArgumentTypeError(
            f"level indices must be 0..{len(LEVEL_NAMES) - 1}; got {bad}"
        )
    return levels


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument(
        "--image",
        default=DEFAULT_IMAGE,
        help="assembled 68010 image (or set MARBLE_MADNESS_MAIN68K)",
    )
    ap.add_argument("--levels", type=parse_levels, default=parse_levels("0,1,2,3,4,5"))
    ap.add_argument("--out", help="directory for per-level JSON grids")
    ap.add_argument("--manifest", help="write reproducibility hashes as JSON")
    args = ap.parse_args(argv)
    if not args.image:
        ap.error("--image is required unless MARBLE_MADNESS_MAIN68K is set")
    try:
        img = Image(args.image)
    except ValueError as error:
        ap.error(str(error))
    manifests = []
    try:
        for lv in args.levels:
            lvl = build_level(img, lv)
            print(json.dumps(summarise(lvl)))
            manifests.append(level_manifest(lvl))
            for w in lvl.warnings[:12]:
                print("  WARN", w, file=sys.stderr)
            if args.out:
                out = Path(args.out)
                out.mkdir(parents=True, exist_ok=True)
                (out / f"{lvl.name}.json").write_text(
                    json.dumps(
                        level_document(img, lvl), separators=(",", ":"), sort_keys=True
                    )
                    + "\n"
                )
        if args.manifest:
            manifest = {
                "format": "arcade-terrain-reproducibility-manifest-v1",
                "source_image_sha256": img.sha256,
                "declarations": {
                    "physical_domain": "one cell per encoded staggered-grid vertex",
                    "physical_corner_order": "P00,P10,P11,P01 from adjacent vertices",
                    "collision_triangle_mask": "3 for every declared physical cell",
                    "render_mask": "non-authoritative visible-top candidate only",
                    "runtime_dynamic": "uncaptured words remain null/unresolved",
                },
                "levels": manifests,
            }
            Path(args.manifest).write_text(
                json.dumps(manifest, indent=2, sort_keys=True) + "\n"
            )
    except (OSError, IndexError, struct.error, ValueError) as error:
        ap.error(f"decode/export failed: {error}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
