#!/usr/bin/env python3
"""Writes the tiny "Thin" placeholder fonts used by src/app/titlebar_fonts.cpp (Windows only).

Why they exist: see src/app/titlebar_fonts.h. In short, Qt 6.12 paints a hidden image of its
own title bar on every window state change, with QFont::Thin requests for the system message
font family ("Segoe UI") and the icon font ("Segoe Fluent Icons" / "Segoe MDL2 Assets").
Those families have no Thin style, the match is not exact, and Qt then reads every installed
font (~0.7 s with ~1500 fonts) inside the first maximize. A registered Thin style with the
same family name makes the match exact.

Each font is made from scratch here (no third-party font data):
  - family name = the requested family, style "Thin", OS/2 weight 100, proportional;
  - two glyphs: .notdef (a box, never used) and one empty glyph;
  - a cmap (format 4) that maps every BMP code point to the empty glyph, so Qt never looks
    for a fallback font for the title text or the four title-bar icons.

Uses only the Python standard library. Run from the repository root:
    python tools/titlebar-font/make_titlebar_fonts.py
"""

import struct
import sys
from pathlib import Path

FAMILIES = {
    "segoe-ui-thin.ttf": "Segoe UI",
    "segoe-fluent-icons-thin.ttf": "Segoe Fluent Icons",
    "segoe-mdl2-assets-thin.ttf": "Segoe MDL2 Assets",
}
STYLE = "Thin"
WEIGHT = 100
UNITS_PER_EM = 1000
ASCENT = 800
DESCENT = 200
ADVANCE = 500
OUT_DIR = Path(__file__).resolve().parents[2] / "src" / "app" / "resources" / "fonts"


def checksum(data: bytes) -> int:
    data += b"\0" * (-len(data) % 4)
    return sum(struct.unpack(f">{len(data) // 4}L", data)) & 0xFFFFFFFF


def glyf_and_loca():
    # Glyph 0 (.notdef): one rectangle contour. Glyph 1: empty (zero length).
    x0, y0, x1, y1 = 50, 0, 450, 700
    notdef = struct.pack(">hhhhh", 1, x0, y0, x1, y1)  # numberOfContours, bbox
    notdef += struct.pack(">H", 3)  # endPtsOfContours
    notdef += struct.pack(">H", 0)  # instructionLength
    notdef += bytes([1, 1, 1, 1])  # flags: on-curve, long x/y
    xs = [x0, x1, x1, x0]
    ys = [y0, y0, y1, y1]
    prev = 0
    for x in xs:
        notdef += struct.pack(">h", x - prev)
        prev = x
    prev = 0
    for y in ys:
        notdef += struct.pack(">h", y - prev)
        prev = y
    notdef += b"\0" * (-len(notdef) % 4)
    glyf = notdef
    loca = struct.pack(">HHH", 0, len(notdef) // 2, len(notdef) // 2)  # short format
    return glyf, loca, (x0, y0, x1, y1)


def cmap_table() -> bytes:
    # Format 4: 256 segments of 256 code points each (U+0000..U+FFFE), all pointing
    # (idRangeOffset) at the same 256-entry glyphIdArray of 1s, then the final segment
    # U+FFFF -> glyph 0 that the OpenType spec requires (Windows refuses the font without it).
    blocks = 256
    seg_count = blocks + 1
    starts = [b * 256 for b in range(blocks)] + [0xFFFF]
    ends = [min(b * 256 + 255, 0xFFFE) for b in range(blocks)] + [0xFFFF]
    deltas = [0] * blocks + [1]
    range_offsets = [(seg_count - i) * 2 for i in range(blocks)] + [0]
    glyph_ids = [1] * 256
    entry_selector = seg_count.bit_length() - 1
    search_range = 2 * (1 << entry_selector)
    range_shift = 2 * seg_count - search_range
    body = struct.pack(">HHHH", seg_count * 2, search_range, entry_selector, range_shift)
    body += struct.pack(f">{seg_count}H", *ends) + struct.pack(">H", 0)
    body += struct.pack(f">{seg_count}H", *starts)
    body += struct.pack(f">{seg_count}h", *deltas)
    body += struct.pack(f">{seg_count}H", *range_offsets)
    body += struct.pack(f">{len(glyph_ids)}H", *glyph_ids)
    subtable = struct.pack(">HHH", 4, 6 + len(body), 0) + body
    # Two encoding records (Unicode BMP and Windows Unicode BMP) share the subtable.
    header = struct.pack(">HH", 0, 2)
    offset = 4 + 2 * 8
    header += struct.pack(">HHL", 0, 3, offset) + struct.pack(">HHL", 3, 1, offset)
    return header + subtable


def name_table(family: str) -> bytes:
    full = f"{family} {STYLE}"
    postscript = full.replace(" ", "") + "-DUO"
    records = {
        0: "Made for the DUO file manager. Placeholder: no visible glyphs.",
        1: family,
        2: STYLE,
        3: f"DUO:{postscript}",
        4: full,
        5: "Version 1.000",
        6: postscript,
    }
    strings = b""
    entries = b""
    for name_id, text in records.items():
        raw = text.encode("utf-16-be")
        entries += struct.pack(">HHHHHH", 3, 1, 0x409, name_id, len(raw), len(strings))
        strings += raw
    header = struct.pack(">HHH", 0, len(records), 6 + len(entries))
    return header + entries + strings


def os2_table() -> bytes:
    return struct.pack(
        ">HhHHH" "hhhhhhhh" "hhh" "10s" "LLLL" "4s" "HHH" "hhh" "HH" "LL" "hh" "HHH",
        4,  # version
        ADVANCE,  # xAvgCharWidth
        WEIGHT,  # usWeightClass
        5,  # usWidthClass (normal)
        0,  # fsType (installable)
        650, 600, 0, 75,  # subscript size/offset
        650, 600, 0, 350,  # superscript size/offset
        50, 250,  # strikeout size/position
        0,  # sFamilyClass
        bytes([2, 0, 0, 0, 0, 0, 0, 0, 0, 0]),  # panose: text, rest "any" (proportional)
        (1 << 0) | (1 << 9),  # ulUnicodeRange1: Basic Latin, Cyrillic
        1 << (60 - 32),  # ulUnicodeRange2: Private Use Area (bit 60)
        0,
        0,
        b"DUO ",  # achVendID
        0x0040,  # fsSelection: REGULAR
        0x0020, 0xFFFF,  # first/last char index
        ASCENT, -DESCENT, 0,  # typo ascender/descender/line gap
        ASCENT, DESCENT,  # win ascent/descent
        (1 << 0) | (1 << 2),  # ulCodePageRange1: Latin 1, Cyrillic
        0,
        500, 700,  # sxHeight, sCapHeight
        0, 0x20, 0,  # default char, break char, max context
    )


def build_font(family: str) -> bytes:
    glyf, loca, bbox = glyf_and_loca()
    num_glyphs = 2
    head = struct.pack(
        ">HHLLLHHqqhhhhHHhhh",
        1, 0,  # version
        0x00010000,  # fontRevision 1.0
        0,  # checksumAdjustment (filled in below)
        0x5F0F3CF5,  # magic
        0x000B,  # flags
        UNITS_PER_EM,
        0, 0,  # created, modified
        *bbox,
        0,  # macStyle
        8,  # lowestRecPPEM
        2,  # fontDirectionHint
        0,  # indexToLocFormat: short
        0,  # glyphDataFormat
    )
    hhea = struct.pack(
        ">HHhhhHhhhhhhhhhhhH",
        1, 0,
        ASCENT, -DESCENT, 0,
        ADVANCE,  # advanceWidthMax
        0, 0, bbox[2],  # min lsb, min rsb, x max extent
        1, 0, 0,  # caret slope rise/run, offset
        0, 0, 0, 0,  # reserved
        0,  # metricDataFormat
        num_glyphs,  # numberOfHMetrics
    )
    hmtx = struct.pack(">HhHh", ADVANCE, bbox[0], ADVANCE, 0)
    maxp = struct.pack(">LHHHHHHHHHHHHHH", 0x00010000, num_glyphs, 4, 1, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0)
    post = struct.pack(">LLhhLLLLL", 0x00030000, 0, -75, 50, 0, 0, 0, 0, 0)  # isFixedPitch = 0

    tables = {
        b"OS/2": os2_table(),
        b"cmap": cmap_table(),
        b"glyf": glyf,
        b"head": head,
        b"hhea": hhea,
        b"hmtx": hmtx,
        b"loca": loca,
        b"maxp": maxp,
        b"name": name_table(family),
        b"post": post,
    }
    tags = sorted(tables)
    num_tables = len(tags)
    entry_selector = num_tables.bit_length() - 1
    search_range = (1 << entry_selector) * 16
    directory = struct.pack(">LHHHH", 0x00010000, num_tables, search_range, entry_selector,
                            num_tables * 16 - search_range)
    offset = 12 + 16 * num_tables
    body = b""
    for tag in tags:
        data = tables[tag]
        directory += struct.pack(">4sLLL", tag, checksum(data), offset + len(body), len(data))
        body += data + b"\0" * (-len(data) % 4)
    font = bytearray(directory + body)
    # Find the head table's offset in the directory and set checksumAdjustment.
    head_offset = 0
    for i in range(num_tables):
        tag, _, table_offset, _ = struct.unpack_from(">4sLLL", font, 12 + 16 * i)
        if tag == b"head":
            head_offset = table_offset
    adjustment = (0xB1B0AFBA - checksum(bytes(font))) & 0xFFFFFFFF
    struct.pack_into(">L", font, head_offset + 8, adjustment)
    return bytes(font)


def main() -> int:
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    for file_name, family in FAMILIES.items():
        data = build_font(family)
        (OUT_DIR / file_name).write_bytes(data)
        print(f"{file_name}: {family} {STYLE}, {len(data)} bytes")
    return 0


if __name__ == "__main__":
    sys.exit(main())
