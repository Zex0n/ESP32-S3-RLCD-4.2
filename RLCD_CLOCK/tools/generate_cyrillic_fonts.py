#!/usr/bin/env python3
"""Regenerate the display fonts with Cyrillic glyphs for the Russian UI.

What it does:
  1. zh_font_16.c        - appends Cyrillic (U+0401, U+0410-U+044F, U+0451)
                           plus en/em dashes to the existing font, keeping all
                           original glyphs (Latin + CJK) byte-identical.
  2. zh_flip_lunar_22.c  - fully regenerated at 24 px (ASCII + Cyrillic); the
                           lunar calendar texts are Russian now, so the old
                           Chinese subset is no longer needed.
  3. zh_pomodoro_title_24.c - same 24 px Cyrillic font under the pomodoro name.
  4. zh_calendar_11.c    - 11 px Cyrillic font for the calendar page superscript
                           lunar dates and the festival legend.

Glyphs are rendered with Pillow (FreeType) from DejaVuSans.ttf bundled with
LVGL. Run from the repository root:

    python RLCD_CLOCK/tools/generate_cyrillic_fonts.py

Requires: pip install pillow
"""

import math
import re
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

REPO_ROOT = Path(__file__).resolve().parents[2]
ASSETS = REPO_ROOT / "RLCD_CLOCK" / "main" / "assets"
DEFAULT_TTF = (
    REPO_ROOT
    / "RLCD_CLOCK"
    / "managed_components"
    / "lvgl__lvgl"
    / "scripts"
    / "built_in_font"
    / "DejaVuSans.ttf"
)

# Cyrillic: Yo, A-ZH...A-YA (upper+lower), yo. Plus en/em dash used by UI texts.
CYRILLIC_CODEPOINTS = [0x0401] + list(range(0x0410, 0x0450)) + [0x0451]
DASH_CODEPOINTS = [0x2013, 0x2014]


def render_glyphs(ttf_path, size_px, codepoints):
    """Render codepoints at size_px, 1 bpp. Returns list of glyph dicts."""
    font = ImageFont.truetype(str(ttf_path), size_px)
    ascent, _descent = font.getmetrics()
    glyphs = []
    for cp in codepoints:
        ch = chr(cp)
        canvas = Image.new("1", (size_px * 3, size_px * 3), 0)
        draw = ImageDraw.Draw(canvas)
        # Anchor "la": (0,0) is the left end of the ascender top line, so the
        # ink top relative to the baseline is ascent - y0.
        draw.text((0, 0), ch, font=font, fill=1, anchor="la")
        bbox = canvas.getbbox()
        advance = font.getlength(ch)
        adv_w = int(round(advance * 16))
        if bbox is None:
            glyphs.append(
                dict(cp=cp, adv_w=adv_w, box_w=0, box_h=0, ofs_x=0, ofs_y=0, data=b"")
            )
            continue
        x0, y0, x1, y1 = bbox
        box_w = x1 - x0
        box_h = y1 - y0
        # LVGL ofs_y is (distance from baseline to bitmap top) - box_h.
        bitmap_top = ascent - y0
        ofs_y = bitmap_top - box_h
        # Repack rows (Pillow pads rows to whole bytes) into a continuous
        # MSB-first bit stream, which is what LVGL fmt_txt expects.
        cropped = canvas.crop(bbox)
        row_bytes = (box_w + 7) // 8
        raw = cropped.tobytes()
        bits = bytearray()
        acc = 0
        nbits = 0
        for y in range(box_h):
            for x in range(box_w):
                byte = raw[y * row_bytes + (x >> 3)]
                bit = (byte >> (7 - (x & 7))) & 1
                acc = (acc << 1) | bit
                nbits += 1
                if nbits == 8:
                    bits.append(acc)
                    acc = 0
                    nbits = 0
        if nbits:
            bits.append(acc << (8 - nbits))
        glyphs.append(
            dict(
                cp=cp,
                adv_w=adv_w,
                box_w=box_w,
                box_h=box_h,
                ofs_x=x0,
                ofs_y=ofs_y,
                data=bytes(bits),
            )
        )
    return glyphs


def format_bitmap_bytes(glyphs):
    """Emit the glyph_bitmap array body with per-glyph comments."""
    lines = []
    for g in glyphs:
        ch = chr(g["cp"])
        comment = ch if ch.isprintable() else "?"
        lines.append(f'    /* U+{g["cp"]:04X} "{comment}" */')
        if not g["data"]:
            lines.append("    0x0,")
            continue
        data = g["data"]
        for i in range(0, len(data), 12):
            chunk = ", ".join(f"0x{b:x}" for b in data[i : i + 12])
            lines.append(f"    {chunk},")
    return "\n".join(lines)


def format_glyph_dsc(glyphs, first_bitmap_index):
    lines = []
    index = first_bitmap_index
    for g in glyphs:
        lines.append(
            "    {.bitmap_index = %d, .adv_w = %d, .box_w = %d, .box_h = %d, "
            ".ofs_x = %d, .ofs_y = %d},"
            % (index, g["adv_w"], g["box_w"], g["box_h"], g["ofs_x"], g["ofs_y"])
        )
        # Empty glyphs are emitted as a single 0x0 byte in glyph_bitmap (same
        # convention as lv_font_conv), so they advance the index by one.
        index += len(g["data"]) if g["data"] else 1
    return "\n".join(lines)


def sparse_list(codepoints, base):
    offsets = ", ".join(f"0x{cp - base:x}" for cp in codepoints)
    return offsets


def write_text_lf(path, text):
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)


def append_to_zh_font_16(ttf_path):
    path = ASSETS / "zh_font_16.c"
    text = path.read_text(encoding="utf-8")

    glyphs = render_glyphs(ttf_path, 16, CYRILLIC_CODEPOINTS + DASH_CODEPOINTS)

    # Locate the glyph_dsc block and compute the total bitmap size and the
    # number of existing glyph descriptors (including the reserved id 0).
    dsc_match = re.search(
        r"static const lv_font_fmt_txt_glyph_dsc_t glyph_dsc\[\] = \{\n(.*?)\n\};",
        text,
        re.S,
    )
    if not dsc_match:
        raise RuntimeError("glyph_dsc block not found")
    dsc_body = dsc_match.group(1)
    entries = re.findall(
        r"\{\.bitmap_index = (\d+), \.adv_w = (\d+), \.box_w = (\d+), "
        r"\.box_h = (\d+), \.ofs_x = (-?\d+), \.ofs_y = (-?\d+)\}",
        dsc_body,
    )
    if not entries:
        raise RuntimeError("no glyph_dsc entries parsed")
    last = entries[-1]
    total_bitmap = int(last[0]) + math.ceil(int(last[2]) * int(last[3]) / 8)
    glyph_count = len(entries)

    # 1. Append glyph bitmaps before the end of glyph_bitmap[].
    bitmap_end = text.index("/*---------------------\n *  GLYPH DESCRIPTION")
    insert_at = text.rindex("};", 0, bitmap_end)
    bitmap_body = format_bitmap_bytes(glyphs)
    text = (
        text[:insert_at]
        + "\n    /* Cyrillic and dashes appended for the Russian UI */\n"
        + bitmap_body
        + "\n};\n\n"
        + text[insert_at + 2 :].lstrip("\n")
    )

    # 2. Append glyph descriptors.
    dsc_match = re.search(
        r"static const lv_font_fmt_txt_glyph_dsc_t glyph_dsc\[\] = \{\n(.*?)\n\};",
        text,
        re.S,
    )
    insert_at = dsc_match.end() - 2
    dsc_body = format_glyph_dsc(glyphs, total_bitmap)
    text = text[:insert_at] + "\n" + dsc_body + "\n};" + text[insert_at + 2 :]

    # 3. Add the unicode offset list and the new cmaps.
    cyrillic_list = sparse_list(CYRILLIC_CODEPOINTS, 0x400)
    list_decl = (
        "static const uint16_t unicode_list_cyrillic[] = {\n"
        f"    {cyrillic_list}\n"
        "};\n\n"
    )
    cmaps_marker = "/*Collect the unicode lists and glyph_id offsets*/"
    text = text.replace(cmaps_marker, list_decl + cmaps_marker, 1)

    new_cmaps = (
        "    {\n"
        f"        .range_start = 1024, .range_length = 82, .glyph_id_start = {glyph_count},\n"
        f"        .unicode_list = unicode_list_cyrillic, .glyph_id_ofs_list = NULL, "
        f".list_length = {len(CYRILLIC_CODEPOINTS)}, .type = LV_FONT_FMT_TXT_CMAP_SPARSE_TINY\n"
        "    },\n"
        "    {\n"
        f"        .range_start = 8211, .range_length = 2, .glyph_id_start = {glyph_count + len(CYRILLIC_CODEPOINTS)},\n"
        "        .unicode_list = NULL, .glyph_id_ofs_list = NULL, .list_length = 0, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY\n"
        "    }\n"
    )
    cmaps_match = re.search(
        r"static const lv_font_fmt_txt_cmap_t cmaps\[\] =\n\{\n(.*?)\n\};", text, re.S
    )
    if not cmaps_match:
        raise RuntimeError("cmaps block not found")
    insert_at = cmaps_match.end() - 2
    text = text[:insert_at] + ",\n" + new_cmaps.rstrip("\n") + "\n};" + text[insert_at + 2 :]

    # 4. Bump the cmap count (88 -> 90).
    text, n = re.subn(r"\.cmap_num = 88,", ".cmap_num = 90,", text)
    if n != 1:
        raise RuntimeError("cmap_num update failed")

    # 5. Document the regeneration command in the header.
    text = text.replace(
        "--output RLCD_CLOCK/main/assets/zh_font_16.c",
        "--output RLCD_CLOCK/main/assets/zh_font_16.c\n"
        " * Cyrillic glyphs (U+0401, U+0410-U+044F, U+0451, U+2013-U+2014) were\n"
        " * appended from DejaVuSans.ttf by tools/generate_cyrillic_fonts.py.",
        1,
    )

    write_text_lf(path, text)
    print(f"zh_font_16.c: appended {len(glyphs)} glyphs "
          f"({len(CYRILLIC_CODEPOINTS)} Cyrillic + {len(DASH_CODEPOINTS)} dashes), "
          f"bitmap base {total_bitmap}, first new id {glyph_count}")


def generate_font(ttf_path, size_px, font_name, guard, output, comment):
    codepoints = list(range(0x20, 0x7F)) + CYRILLIC_CODEPOINTS + DASH_CODEPOINTS
    glyphs = render_glyphs(ttf_path, size_px, codepoints)

    max_above = 0
    max_below = 0
    for g in glyphs:
        bitmap_top = g["box_h"] + g["ofs_y"]
        max_above = max(max_above, bitmap_top)
        max_below = max(max_below, -g["ofs_y"])
    line_height = max_above + max_below
    base_line = max_below

    ascii_glyphs = glyphs[:95]
    cyrillic_glyphs = glyphs[95 : 95 + len(CYRILLIC_CODEPOINTS)]
    dash_glyphs = glyphs[-len(DASH_CODEPOINTS) :]

    parts = []
    parts.append(f"/* {comment} */")
    parts.append("/*******************************************************************************")
    parts.append(f" * Size: {size_px} px")
    parts.append(" * Bpp: 1")
    parts.append(" * Generated by tools/generate_cyrillic_fonts.py from DejaVuSans.ttf")
    parts.append(" * (ASCII 0x20-0x7E, Cyrillic U+0401/U+0410-U+044F/U+0451, U+2013-U+2014).")
    parts.append(" ******************************************************************************/")
    parts.append("")
    parts.append("#ifdef LV_LVGL_H_INCLUDE_SIMPLE")
    parts.append('#include "lvgl.h"')
    parts.append("#else")
    parts.append('#include "lvgl.h"')
    parts.append("#endif")
    parts.append("")
    parts.append(f"#ifndef {guard}")
    parts.append(f"#define {guard} 1")
    parts.append("#endif")
    parts.append("")
    parts.append(f"#if {guard}")
    parts.append("")
    parts.append("/*-----------------")
    parts.append(" *    BITMAPS")
    parts.append(" *----------------*/")
    parts.append("")
    parts.append("/*Store the image of the glyphs*/")
    parts.append("static LV_ATTRIBUTE_LARGE_CONST const uint8_t glyph_bitmap[] = {")
    parts.append(format_bitmap_bytes(glyphs))
    parts.append("};")
    parts.append("")
    parts.append("")
    parts.append("/*---------------------")
    parts.append(" *  GLYPH DESCRIPTION")
    parts.append(" *--------------------*/")
    parts.append("")
    parts.append("static const lv_font_fmt_txt_glyph_dsc_t glyph_dsc[] = {")
    parts.append(
        "    {.bitmap_index = 0, .adv_w = 0, .box_w = 0, .box_h = 0, .ofs_x = 0, .ofs_y = 0} /* id = 0 reserved */,"
    )
    parts.append(format_glyph_dsc(glyphs, 0))
    parts.append("};")
    parts.append("")
    parts.append("/*-------------------")
    parts.append(" *  CHARACTER MAPPING")
    parts.append(" *------------------*/")
    parts.append("")
    parts.append("static const uint16_t unicode_list_1[] = {")
    parts.append(f"    {sparse_list(CYRILLIC_CODEPOINTS, 0x400)}")
    parts.append("};")
    parts.append("")
    parts.append("/*Collect the unicode lists and glyph_id offsets*/")
    parts.append("static const lv_font_fmt_txt_cmap_t cmaps[] =")
    parts.append("{")
    parts.append("    {")
    parts.append("        .range_start = 32, .range_length = 95, .glyph_id_start = 1,")
    parts.append("        .unicode_list = NULL, .glyph_id_ofs_list = NULL, .list_length = 0, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY")
    parts.append("    },")
    parts.append("    {")
    parts.append(f"        .range_start = 1024, .range_length = 82, .glyph_id_start = {1 + len(ascii_glyphs)},")
    parts.append(f"        .unicode_list = unicode_list_1, .glyph_id_ofs_list = NULL, .list_length = {len(CYRILLIC_CODEPOINTS)}, .type = LV_FONT_FMT_TXT_CMAP_SPARSE_TINY")
    parts.append("    },")
    parts.append("    {")
    parts.append(f"        .range_start = 8211, .range_length = 2, .glyph_id_start = {1 + len(ascii_glyphs) + len(cyrillic_glyphs)},")
    parts.append("        .unicode_list = NULL, .glyph_id_ofs_list = NULL, .list_length = 0, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY")
    parts.append("    }")
    parts.append("};")
    parts.append("")
    parts.append("")
    parts.append("/*--------------------")
    parts.append(" *  ALL CUSTOM DATA")
    parts.append(" *--------------------*/")
    parts.append("")
    parts.append("#if LVGL_VERSION_MAJOR == 8")
    parts.append("/*Store all the custom data of the font*/")
    parts.append("static  lv_font_fmt_txt_glyph_cache_t cache;")
    parts.append("#endif")
    parts.append("")
    parts.append("#if LVGL_VERSION_MAJOR >= 8")
    parts.append("static const lv_font_fmt_txt_dsc_t font_dsc = {")
    parts.append("#else")
    parts.append("static lv_font_fmt_txt_dsc_t font_dsc = {")
    parts.append("#endif")
    parts.append("    .glyph_bitmap = glyph_bitmap,")
    parts.append("    .glyph_dsc = glyph_dsc,")
    parts.append("    .cmaps = cmaps,")
    parts.append("    .kern_dsc = NULL,")
    parts.append("    .kern_scale = 0,")
    parts.append("    .cmap_num = 3,")
    parts.append("    .bpp = 1,")
    parts.append("    .kern_classes = 0,")
    parts.append("    .bitmap_format = 0,")
    parts.append("#if LVGL_VERSION_MAJOR == 8")
    parts.append("    .cache = &cache")
    parts.append("#endif")
    parts.append("};")
    parts.append("")
    parts.append("extern const lv_font_t lv_font_montserrat_14;")
    parts.append("")
    parts.append("")
    parts.append("/*-----------------")
    parts.append(" *  PUBLIC FONT")
    parts.append(" *----------------*/")
    parts.append("")
    parts.append("/*Initialize a public general font descriptor*/")
    parts.append("#if LVGL_VERSION_MAJOR >= 8")
    parts.append(f"const lv_font_t {font_name} = {{")
    parts.append("#else")
    parts.append(f"lv_font_t {font_name} = {{")
    parts.append("#endif")
    parts.append("    .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt,    /*Function pointer to get glyph's data*/")
    parts.append("    .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,    /*Function pointer to get glyph's bitmap*/")
    parts.append(f"    .line_height = {line_height},          /*The maximum line height required by the font*/")
    parts.append(f"    .base_line = {base_line},             /*Baseline measured from the bottom of the line*/")
    parts.append("#if !(LVGL_VERSION_MAJOR == 6 && LVGL_VERSION_MINOR == 0)")
    parts.append("    .subpx = LV_FONT_SUBPX_NONE,")
    parts.append("#endif")
    parts.append("#if LV_VERSION_CHECK(7, 4, 0) || LVGL_VERSION_MAJOR >= 8")
    parts.append("    .underline_position = -1,")
    parts.append("    .underline_thickness = 1,")
    parts.append("#endif")
    parts.append("    .dsc = &font_dsc,          /*The custom font data. Will be accessed by `get_glyph_bitmap/dsc` */")
    parts.append("#if LV_VERSION_CHECK(8, 2, 0) || LVGL_VERSION_MAJOR >= 9")
    parts.append("    .fallback = &lv_font_montserrat_14,")
    parts.append("#endif")
    parts.append("    .user_data = NULL,")
    parts.append("};")
    parts.append("")
    parts.append("")
    parts.append(f"#endif /*#if {guard}*/")
    parts.append("")

    write_text_lf(output, "\n".join(parts))
    print(f"{output.name}: {len(glyphs)} glyphs, line_height={line_height}, base_line={base_line}")


def main():
    ttf = Path(sys.argv[1]) if len(sys.argv) > 1 else DEFAULT_TTF
    if not ttf.exists():
        raise SystemExit(f"TTF not found: {ttf}")
    append_to_zh_font_16(ttf)
    generate_font(
        ttf,
        24,
        "zh_flip_lunar_22",
        "ZH_FLIP_LUNAR_22",
        ASSETS / "zh_flip_lunar_22.c",
        "Лунный календарь/дата-карта: 24px ASCII+кириллица (имя символа сохранено).",
    )
    generate_font(
        ttf,
        24,
        "zh_pomodoro_title_24",
        "ZH_POMODORO_TITLE_24",
        ASSETS / "zh_pomodoro_title_24.c",
        "Заголовок помодоро: 24px ASCII+кириллица (имя символа сохранено).",
    )
    generate_font(
        ttf,
        11,
        "zh_calendar_11",
        "ZH_CALENDAR_11",
        ASSETS / "zh_calendar_11.c",
        "Календарь: 11px ASCII+кириллица для надстрочных лунных дат и легенды праздников.",
    )


if __name__ == "__main__":
    main()
