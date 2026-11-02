#!/usr/bin/env python3
"""
Generates high-definition procedural/raytraced textures and logo artwork
for Marble Madness: Native HD under assets/hd/ (both PNG and 32-bit BMP).
"""

import math
import os
from PIL import Image, ImageDraw, ImageFilter


def clamp_int(v, lo=0, hi=255):
    return max(lo, min(hi, int(round(v))))


def save_png_and_bmp(img, out_dir, basename):
    img.save(os.path.join(out_dir, f"{basename}.png"), "PNG")
    img.save(os.path.join(out_dir, f"{basename}.bmp"), "BMP")


def make_logo(out_dir):
    """Generates a 1200x340 3D isometric bevelled MARBLE MADNESS logo."""
    w, h = 1200, 340
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))

    glyphs = {
        "M": ["10001", "11011", "10101", "10101", "10001", "10001", "10001"],
        "A": ["01110", "10001", "10001", "11111", "10001", "10001", "10001"],
        "R": ["11110", "10001", "10001", "11110", "10100", "10010", "10001"],
        "B": ["11110", "10001", "10001", "11110", "10001", "10001", "11110"],
        "L": ["10000", "10000", "10000", "10000", "10000", "10000", "11111"],
        "E": ["11111", "10000", "10000", "11110", "10000", "10000", "11111"],
        "D": ["11110", "10001", "10001", "10001", "10001", "10001", "11110"],
        "N": ["10001", "11001", "10101", "10011", "10001", "10001", "10001"],
        "S": ["01111", "10000", "10000", "01110", "00001", "00001", "11110"],
    }

    glow_layer = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    glow_draw = ImageDraw.Draw(glow_layer)
    glow_draw.ellipse([160, 15, 1040, 325], fill=(15, 105, 255, 70))
    glow_layer = glow_layer.filter(ImageFilter.GaussianBlur(radius=30))
    img = Image.alpha_composite(img, glow_layer)
    draw = ImageDraw.Draw(img)

    def render_word(word, start_x, start_y, cell_w, cell_h, shear_x, slope_y, depth, palette_top, palette_bottom):
        for d in range(depth, 0, -1):
            t = d / float(depth)
            r = int(8 + 38 * (1.0 - t))
            g = int(24 + 95 * (1.0 - t))
            b = int(70 + 160 * (1.0 - t))
            col = (r, g, b, 245)
            for idx, ch in enumerate(word):
                grid = glyphs[ch]
                char_x = start_x + idx * (5 * cell_w + cell_w * 1.15)
                for gy, row in enumerate(grid):
                    for gx, bit in enumerate(row):
                        if bit != "1":
                            continue
                        x0 = char_x + gx * cell_w + gy * shear_x
                        y0 = start_y + gy * cell_h + (idx * 5 + gx) * slope_y
                        draw.rectangle(
                            [x0 - d * 0.72, y0 + d * 0.85, x0 + cell_w + 1 - d * 0.72, y0 + cell_h + 1 + d * 0.85],
                            fill=col,
                        )

        for idx, ch in enumerate(word):
            grid = glyphs[ch]
            char_x = start_x + idx * (5 * cell_w + cell_w * 1.15)
            for gy, row in enumerate(grid):
                v = gy / 6.0
                if 0.35 <= v <= 0.52:
                    r, g, b = (242, 253, 255)
                elif v < 0.35:
                    k = v / 0.35
                    r = int(palette_top[0] * (1 - k) + 125 * k)
                    g = int(palette_top[1] * (1 - k) + 220 * k)
                    b = int(palette_top[2] * (1 - k) + 255 * k)
                else:
                    k = (v - 0.52) / 0.48
                    r = int(55 * (1 - k) + palette_bottom[0] * k)
                    g = int(155 * (1 - k) + palette_bottom[1] * k)
                    b = int(248 * (1 - k) + palette_bottom[2] * k)
                for gx, bit in enumerate(row):
                    if bit != "1":
                        continue
                    x0 = char_x + gx * cell_w + gy * shear_x
                    y0 = start_y + gy * cell_h + (idx * 5 + gx) * slope_y
                    draw.rectangle([x0, y0, x0 + cell_w + 1, y0 + cell_h + 1], fill=(r, g, b, 255))
                    if gy == 0 or grid[gy - 1][gx] == "0":
                        draw.line([x0, y0, x0 + cell_w + 1, y0], fill=(255, 255, 255, 240), width=2)
                    if gx == 0 or grid[gy][gx - 1] == "0":
                        draw.line([x0, y0, x0, y0 + cell_h + 1], fill=(205, 248, 255, 215), width=2)

    render_word(
        "MARBLE",
        start_x=230,
        start_y=36,
        cell_w=19,
        cell_h=15,
        shear_x=-2.2,
        slope_y=-1.4,
        depth=16,
        palette_top=(115, 230, 255),
        palette_bottom=(25, 95, 215),
    )
    render_word(
        "MADNESS",
        start_x=175,
        start_y=158,
        cell_w=20,
        cell_h=16,
        shear_x=-2.2,
        slope_y=-1.4,
        depth=18,
        palette_top=(140, 238, 255),
        palette_bottom=(35, 115, 240),
    )
    save_png_and_bmp(img, out_dir, "logo_marble_madness")


def make_tile_textures(out_dir):
    size = 128
    # 1. Stone tile texture (neutral grayscale/tintable bevel + crisp arcade grid frame + subtle facet)
    stone = Image.new("RGBA", (size, size))
    sp = stone.load()
    for y in range(size):
        v = y / float(size - 1)
        for x in range(size):
            u = x / float(size - 1)
            edge_dist = min(u, 1.0 - u, v, 1.0 - v)
            # Outer dark grid seam + inner bright bevel
            if edge_dist < 0.032:
                val = 115
            elif edge_dist < 0.075:
                # Top-left bevel brighter, bottom-right bevel darker
                bevel = 1.0 if (u + v < 1.0) else -0.85
                val = 232 + int(22 * bevel)
            else:
                # Subtle pillowed radial luminance + fine architectural micro-pattern
                cx, cy = u - 0.5, v - 0.5
                r2 = cx * cx + cy * cy
                grid_sub = math.sin(u * math.pi * 4.0) * math.sin(v * math.pi * 4.0) * 3.5
                diag = (cx + cy) * -14.0
                val = clamp_int(238 - r2 * 38.0 + grid_sub + diag)
            sp[x, y] = (val, val, val, 255)
    save_png_and_bmp(stone, out_dir, "tile_stone")

    # 2. Ice tile texture (crystalline specular streaks + bright frosty border)
    ice = Image.new("RGBA", (size, size))
    ip = ice.load()
    for y in range(size):
        v = y / float(size - 1)
        for x in range(size):
            u = x / float(size - 1)
            edge_dist = min(u, 1.0 - u, v, 1.0 - v)
            streak1 = max(0.0, math.sin((u * 1.4 + v * 0.9) * math.pi * 3.0)) ** 6
            streak2 = max(0.0, math.cos((u * 0.8 - v * 1.3) * math.pi * 5.0)) ** 8
            crystal = (streak1 * 26.0 + streak2 * 20.0)
            if edge_dist < 0.03:
                r, g, b = 175, 225, 255
            elif edge_dist < 0.08:
                r, g, b = 240, 252, 255
            else:
                base = 222 + crystal
                r = clamp_int(base * 0.94)
                g = clamp_int(base * 0.99)
                b = clamp_int(min(255, base * 1.05))
            ip[x, y] = (r, g, b, 255)
    save_png_and_bmp(ice, out_dir, "tile_ice")

    # 3. Rubber tile texture (tactile 3x3 recessed grip dimples + cushioned bevel)
    rubber = Image.new("RGBA", (size, size))
    rp = rubber.load()
    for y in range(size):
        v = y / float(size - 1)
        for x in range(size):
            u = x / float(size - 1)
            edge_dist = min(u, 1.0 - u, v, 1.0 - v)
            if edge_dist < 0.035:
                val = 105
            elif edge_dist < 0.085:
                val = 248 if (u + v < 1.0) else 195
            else:
                # 3x3 dimple grid inside [0.12, 0.88]
                gu = (u - 0.14) / 0.72 * 3.0
                gv = (v - 0.14) / 0.72 * 3.0
                val = 228
                if 0.0 <= gu <= 3.0 and 0.0 <= gv <= 3.0:
                    du = (gu - math.floor(gu)) - 0.5
                    dv = (gv - math.floor(gv)) - 0.5
                    d = math.hypot(du, dv)
                    if d < 0.30:
                        # Recessed spherical dimple normal lighting
                        nz = math.sqrt(max(0.0, 1.0 - (d / 0.30) ** 2))
                        nl = (-du * 1.4 - dv * 1.4 + nz) / 1.6
                        val = clamp_int(175 + nl * 55)
            rp[x, y] = (val, val, val, 255)
    save_png_and_bmp(rubber, out_dir, "tile_rubber")

    # 4. Goal tile texture (high-contrast racing checkerboard + glowing gold/emerald trim)
    goal = Image.new("RGBA", (size, size))
    gp = goal.load()
    for y in range(size):
        v = y / float(size - 1)
        for x in range(size):
            u = x / float(size - 1)
            edge_dist = min(u, 1.0 - u, v, 1.0 - v)
            cx = int(math.floor(u * 2.0)) & 1
            cy = int(math.floor(v * 2.0)) & 1
            checker = cx ^ cy
            if edge_dist < 0.045:
                r, g, b = 255, 245, 175
            elif checker == 0:
                r, g, b = 245, 255, 250
            else:
                r, g, b = 75, 145, 120
            gp[x, y] = (r, g, b, 255)
    save_png_and_bmp(goal, out_dir, "tile_goal")

    # 5. Raytraced 3D Bumper Dome texture (128x128)
    bumper = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    bp = bumper.load()
    for y in range(size):
        v = (y + 0.5) / (size * 0.5) - 1.0
        for x in range(size):
            u = (x + 0.5) / (size * 0.5) - 1.0
            r = math.hypot(u, v)
            if r > 1.0:
                continue
            alpha = clamp_int((1.0 - r) * 45.0 * 255.0)
            if r > 0.82:
                # Metallic chrome outer ring
                ring_t = (r - 0.82) / 0.18
                chrome = 190 + 65 * math.cos(ring_t * math.pi * 2.0 - u * 2.5 - v * 2.5)
                c = clamp_int(chrome)
                bp[x, y] = (c, c, clamp_int(c * 1.04), alpha)
            else:
                nr = r / 0.82
                nx = u / 0.82
                ny = v / 0.82
                nz = math.sqrt(max(0.0, 1.0 - nr * nr))
                # Directional light from top-left
                diff = max(0.0, -0.45 * nx - 0.50 * ny + 0.74 * nz)
                spec = max(0.0, -0.35 * nx - 0.42 * ny + 0.84 * nz) ** 28
                rim = (1.0 - nz) ** 2.5
                base = clamp_int((0.35 + 0.65 * diff + 0.35 * rim) * 240.0 + spec * 220.0)
                bp[x, y] = (base, base, base, alpha)
    save_png_and_bmp(bumper, out_dir, "bumper_dome")


def make_textures(out_dir):
    os.makedirs(out_dir, exist_ok=True)
    make_logo(out_dir)
    make_tile_textures(out_dir)
    print("Generated HD assets (PNG + BMP) in", out_dir)


if __name__ == "__main__":
    make_textures(os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "assets", "hd"))
