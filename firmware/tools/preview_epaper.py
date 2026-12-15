"""Preview the epaper layout and optionally generate its CFB fonts (Pillow required).

Font pixels are read from Zephyr's Apache-2.0 cfb_fonts.c / DroidSansMono data.
"""
import argparse
from pathlib import Path
import re
from PIL import Image


def load_font(source, width, height):
    """Read a default vertically packed CFB font from the SDK."""
    name = f"cfb_font_{width}{height}"
    match = re.search(rf"{name}\[95\]\[\d+\] = \{{(.*?)^\}};", source, re.S | re.M)
    if match is None:
        raise ValueError(f"Missing font {name}")
    data = bytes(int(v, 16) for v in re.findall(r"0x([0-9a-fA-F]{2})", match[1]))
    assert len(data) == 95 * width * height // 8
    return width, height, data


def glyph_bitmap(face, char, target=None):
    """Decode a CFB glyph and scale it using nearest-neighbour sampling."""
    width, height, data = face
    base = (ord(char) - 32) * width * height // 8
    glyph = Image.new("1", (width, height), 0)
    for x in range(width):
        for y in range(height):
            if data[base + (x * height + y) // 8] & (1 << (y % 8)):
                glyph.putpixel((x, y), 1)
    if target is not None:
        width, visible_height, packed_height = target
        scaled = glyph.resize((width, visible_height), Image.Resampling.NEAREST)
        glyph = Image.new("1", (width, packed_height), 0)
        glyph.paste(scaled, (0, 0))
    return glyph


def generate_fonts(root, entries):
    """Generate flash-resident CO2, environment and footer fonts, packed for CFB."""
    lines = [
        "/**", " * @file epaper_font.c",
        " * @brief Store epaper digit and footer fonts in flash for Zephyr CFB.",
        " * Generated from tools/preview_epaper.py --generate-font.",
        " * Derived from Zephyr cfb_fonts.c / DroidSansMono.ttf bitmap font data.",
        " * Copyright (c) 2018 PHYTEC Messtechnik GmbH",
        " * Copyright (C) 2008 The Android Open Source Project",
        " * SPDX-License-Identifier: Apache-2.0", " */", "",
        '#include "epaper_layout.h"', '#include <zephyr/display/cfb.h>', "",
    ]
    for name, face, target, first, last in entries:
        width, _, height = target
        assert height % 8 == 0
        lines.append(f"static const uint8_t {name}_glyphs[{last-first+1}][{width*height//8}] = {{")
        for code in range(first, last + 1):
            glyph = glyph_bitmap(face, chr(code), target)
            packed = [sum(int(bool(glyph.getpixel((x, tile * 8 + bit)))) << bit
                          for bit in range(8))
                      for x in range(width) for tile in range(height // 8)]
            lines.append(f"    /* ASCII {code} */ {{")
            for offset in range(0, len(packed), 16):
                lines.append("        " + ", ".join(f"0x{v:02x}" for v in packed[offset:offset+16]) + ",")
            lines.append("    },")
        lines.extend(["};", "",
            f"FONT_ENTRY_DEFINE(epaper_{name}_font, {width}, {height},",
            f"                  CFB_FONT_MONO_VPACKED, {name}_glyphs, {first}, {last});", ""])
    (root / "src/epaper_font.c").write_text("\n".join(lines))


def main():
    """Generate the reference image and, on request, the matching firmware glyph tables."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sdk", type=Path, default=Path("C:/ncs/v3.4.1/zephyr"))
    parser.add_argument("--co2", default="850")
    parser.add_argument("--temperature", default="27.4")
    parser.add_argument("--humidity", default="69.4")
    parser.add_argument("--battery", default="BAT 65%")
    parser.add_argument("--note", default=None)
    parser.add_argument("--generate-font", action="store_true")
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    header = (root / "src/epaper_layout.h").read_text(encoding="utf-8-sig")
    layout = {n: int(v) for n, v in re.findall(r"#define\s+(EPAPER_\w+)\s+(\d+)", header)}
    source = (args.sdk / "subsys/fb/cfb_fonts.c").read_text()
    small, medium, large = load_font(source, 10, 16), load_font(source, 15, 24), load_font(source, 20, 32)
    value = (layout["EPAPER_VALUE_CELL_WIDTH"], layout["EPAPER_VALUE_GLYPH_HEIGHT"], layout["EPAPER_VALUE_HEIGHT"])
    environment = (layout["EPAPER_ENVIRONMENT_CELL_WIDTH"], layout["EPAPER_ENVIRONMENT_HEIGHT"], layout["EPAPER_ENVIRONMENT_HEIGHT"])
    footer = (layout["EPAPER_FOOTER_CELL_WIDTH"], layout["EPAPER_FOOTER_HEIGHT"], layout["EPAPER_FOOTER_HEIGHT"])
    if args.generate_font:
        generate_fonts(root, [("value", large, value, 45, 57),
                              ("environment", large, environment, 45, 57),
                              ("footer", medium, footer, 32, 90)])
    width, height = layout["EPAPER_WIDTH"], layout["EPAPER_HEIGHT"]
    image = Image.new("1", (width, height), 1)

    def text(value, face, x, y, target=None):
        """Draw text using exactly the same glyph masks used by the generated font."""
        cell_width, cell_height, _ = face
        if target is not None:
            cell_width, _, cell_height = target
        if x < 0:
            x = (width - len(value) * cell_width) // 2
        if x < 0 or x + len(value) * cell_width > width or y + cell_height > height:
            raise ValueError(f"Text exceeds display bounds: {value!r}")
        for index, char in enumerate(value):
            image.paste(0, (x + index * cell_width, y), glyph_bitmap(face, char, target))

    text(args.co2, large, -1, layout["EPAPER_VALUE_Y"], value)
    text("ppm CO2", small, -1, layout["EPAPER_UNIT_Y"])
    for number, y in ((args.temperature, "EPAPER_TEMPERATURE_Y"), (args.humidity, "EPAPER_HUMIDITY_Y")):
        text(number, large, layout["EPAPER_ENVIRONMENT_RIGHT"] - len(number) * environment[0], layout[y], environment)
    text("C", medium, layout["EPAPER_ENVIRONMENT_UNIT_X"], layout["EPAPER_TEMPERATURE_UNIT_Y"])
    text("%RH", medium, layout["EPAPER_ENVIRONMENT_UNIT_X"], layout["EPAPER_HUMIDITY_UNIT_Y"])
    text(args.battery, medium, layout["EPAPER_FOOTER_X"], layout["EPAPER_FOOTER_Y"], footer)
    ppm = int(args.co2)
    note = args.note if args.note is not None else (
        "POOR" if ppm >= layout["EPAPER_CO2_POOR_PPM"] else
        "FAIR" if ppm >= layout["EPAPER_CO2_FAIR_PPM"] else "GOOD")
    text(note, medium, layout["EPAPER_FOOTER_RIGHT"] - len(note) * footer[0], layout["EPAPER_FOOTER_Y"], footer)
    output = root / "docs"
    output.mkdir(exist_ok=True)
    image.save(output / "epaper-preview.png")
    image.resize((width * 3, height * 3), Image.Resampling.NEAREST).save(output / "epaper-preview-3x.png")
    print(output / "epaper-preview.png")


if __name__ == "__main__":
    main()
