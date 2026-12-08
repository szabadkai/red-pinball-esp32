#!/usr/bin/env python3
"""Convert Red Riding Hood sprites + 3 big bosses for Red's Briar Pinball."""

import json
import os
from PIL import Image

ASSET_ROOT = "/Users/levente.szabadkai/Code/aseprite/lrrh_sprites"
OUT_DIR = "/Users/levente.szabadkai/.gemini/antigravity/scratch/red_pinball_esp32"

SPRITES = [
    ("SPR_RED",        "little_red_riding_hood_small"),
    ("SPR_BRAMBLE",    "thorn_brambles_small"),
    ("SPR_MUSHROOM",   "spore_mushroom_small"),
    ("SPR_WISP",       "will_o_wisp_small"),
    ("SPR_WOLF",       "big_bad_wolf"),
    ("SPR_CROW",       "forest_crow_small"),
    ("SPR_TREE",       "living_tree_small"),
    ("SPR_BOAR",       "wild_boar"),
    ("SPR_TOLLKEEPER", "bosses/tollkeeper"),
    ("SPR_BELL_WIDOW", "bosses/bell_widow"),
    ("SPR_WOLF_BOSS",  "bosses/wolf_boss"),
]

TAG_ORDER = ["idle", "run", "attack", "special", "hit", "death"]


def rgb888_to_rgb565_be(r: int, g: int, b: int) -> int:
    v = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
    return ((v & 0xFF) << 8) | ((v >> 8) & 0xFF)


def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    h_lines = [
        "#pragma once",
        "#include <stdint.h>",
        "",
        "// Auto-generated lossless indexed sprite sheets for Red's Briar Pinball",
        "",
        "enum SpriteId : uint8_t {",
    ]
    for idx, (enum_name, _) in enumerate(SPRITES):
        h_lines.append(f"    {enum_name} = {idx},")
    h_lines += [
        f"    SPR_COUNT = {len(SPRITES)}",
        "};",
        "",
        "enum AnimId : uint8_t {",
    ]
    for idx, tag in enumerate(TAG_ORDER):
        h_lines.append(f"    ANIM_{tag.upper()} = {idx},")
    h_lines += [
        f"    ANIM_COUNT = {len(TAG_ORDER)}",
        "};",
        "",
        "struct AnimRange { uint8_t first; uint8_t count; };",
        "struct FrameBBox { uint8_t x0, y0, x1, y1; uint16_t durationMs; };",
        "struct SpriteSheet {",
        "    uint8_t w;",
        "    uint8_t h;",
        "    uint8_t frameCount;",
        "    uint8_t palCount;",
        "    const uint16_t* palette;",
        "    const uint8_t* pixels;",
        "    const FrameBBox* frames;",
        "    AnimRange anims[ANIM_COUNT];",
        "};",
        "",
        "extern const SpriteSheet SPRITE_SHEETS[SPR_COUNT];",
        "",
    ]

    cpp_lines = ['#include "sprites_data.h"', ""]
    total_bytes = 0
    sheet_defs = []

    for enum_name, rel_name in SPRITES:
        c_sym = enum_name.lower()
        img_path = os.path.join(ASSET_ROOT, rel_name + "_sheet.png")
        json_path = os.path.join(ASSET_ROOT, rel_name + "_sheet.json")
        img = Image.open(img_path).convert("RGBA")
        meta = json.load(open(json_path))
        frames = meta["frames"]
        if isinstance(frames, dict):
            frames = list(frames.values())
        fw = frames[0]["frame"]["w"]
        fh = frames[0]["frame"]["h"]
        nframes = len(frames)

        pal_map = {}
        pal_list = [0x0000]
        pixel_bytes = bytearray()
        bboxes = []

        for f in frames:
            fx = f["frame"]["x"]
            fy = f["frame"]["y"]
            dur = int(f.get("duration", 100))
            min_x, min_y = fw, fh
            max_x, max_y = -1, -1
            for y in range(fh):
                for x in range(fw):
                    r, g, b, a = img.getpixel((fx + x, fy + y))
                    if a < 128:
                        pixel_bytes.append(0)
                    else:
                        rgb = (r, g, b)
                        idx = pal_map.get(rgb)
                        if idx is None:
                            idx = len(pal_list)
                            assert idx < 256, f"Palette overflow on {rel_name}"
                            pal_map[rgb] = idx
                            pal_list.append(rgb888_to_rgb565_be(r, g, b))
                        pixel_bytes.append(idx)
                        if x < min_x: min_x = x
                        if y < min_y: min_y = y
                        if x > max_x: max_x = x
                        if y > max_y: max_y = y
            if max_x < min_x:
                min_x, min_y, max_x, max_y = 0, 0, 0, 0
            bboxes.append((min_x, min_y, max_x, max_y, dur))

        tag_map = {t["name"]: (t["from"], t["to"] - t["from"] + 1) for t in meta["meta"]["frameTags"]}
        anim_ranges = [tag_map.get(t, (0, 1)) for t in TAG_ORDER]

        cpp_lines.append(f"static const uint16_t {c_sym}_pal[{len(pal_list)}] = {{")
        for i in range(0, len(pal_list), 12):
            cpp_lines.append("    " + ", ".join(f"0x{c:04X}" for c in pal_list[i:i+12]) + ",")
        cpp_lines.append("};")

        cpp_lines.append(f"static const FrameBBox {c_sym}_frames[{nframes}] = {{")
        for (x0, y0, x1, y1, dur) in bboxes:
            cpp_lines.append(f"    {{{x0}, {y0}, {x1}, {y1}, {dur}}},")
        cpp_lines.append("};")

        cpp_lines.append(f"static const uint8_t {c_sym}_pix[{len(pixel_bytes)}] = {{")
        for i in range(0, len(pixel_bytes), 32):
            cpp_lines.append("    " + ",".join(str(b) for b in pixel_bytes[i:i+32]) + ",")
        cpp_lines.append("};")
        cpp_lines.append("")

        total_bytes += len(pixel_bytes) + len(pal_list) * 2
        anim_str = ", ".join(f"{{{a},{b}}}" for a, b in anim_ranges)
        sheet_defs.append(
            f"    {{{fw}, {fh}, {nframes}, {len(pal_list)}, {c_sym}_pal, {c_sym}_pix, {c_sym}_frames, {{{anim_str}}}}}"
        )

    cpp_lines.append("const SpriteSheet SPRITE_SHEETS[SPR_COUNT] = {")
    cpp_lines.append(",\n".join(sheet_defs))
    cpp_lines.append("};")
    cpp_lines.append("")

    with open(os.path.join(OUT_DIR, "sprites_data.h"), "w") as fp:
        fp.write("\n".join(h_lines))
    with open(os.path.join(OUT_DIR, "sprites_data.cpp"), "w") as fp:
        fp.write("\n".join(cpp_lines))

    print(f"Generated {len(SPRITES)} sheets, {total_bytes / 1024:.1f} KB total")


if __name__ == "__main__":
    main()
