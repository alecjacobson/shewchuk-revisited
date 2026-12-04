#!/usr/bin/env python3
"""How much room a text of a figure needs: its box in the widest font it may be drawn with.

    tools/figure_text.py --measure regular|bold|mono FONT [FONT ...]   # print a table from fonts
    tools/figure_text.py --covers regular|bold|mono FONT [FONT ...]    # is a font inside the table?

A figure names a stack of fonts and ends it with a generic family
(sans-serif, monospace), so the font that draws it is the reader's: the
system font of macOS, Segoe UI, Arial, Roboto, Noto Sans or Liberation Sans,
and on a Linux without those DejaVu Sans, which is as wide as Verdana. The
tools that write the figures (readme_chart.py, comparator_table.py) lay a
figure out with the boxes of this file, and tools/test_figures.py finds with
them the texts that would collide. A box is

    wide:  the sum over the characters of advance(character) * font size
    high:  from ASCENT * font size above the baseline to DESCENT * font size below it

where advance, ASCENT and DESCENT are, for each character and for the line,
the largest value among the fonts that were measured. So a text is in none
of them wider than its box: the boxes of the texts of the two charts are
0.3% to 3.1% wider than those texts in Verdana, the widest, and 3% to 33%
wider than in the system font of macOS.
The line is that of no single font: Segoe UI reaches furthest above the
baseline and Noto Sans furthest below it, and both set a line a tenth
taller than Verdana does. Kerning is not modelled; it makes no text of the
charts wider than its box in the nine fonts a browser drew them with (the
pull request of issue 116 has that comparison). A browser rounds the line
to whole pixels and can make it half a unit taller than the box.

The tables, in thousandths of the font size, each rounded up. Measured with
--measure on the font files of macOS 26, of the DejaVu 2.35 and Liberation
2.1.5 releases, and of Segoe UI 5.28, Noto Sans 1.06, Roboto 2.137 and
Ubuntu 0.83:

  REGULAR  Verdana 5.01x, DejaVu Sans, Arial 5.01.2x, Liberation Sans,
           Helvetica 17.0d1e1, Tahoma 5.01.2x, the system font of macOS (SF,
           21.4d2e1, the instance its file stores), Segoe UI, Noto Sans,
           Roboto and Ubuntu
  BOLD     the bold faces of all of these but the system font and Segoe UI.
           A font-weight of 600 or more is drawn bold by every font without
           a face of that weight. The system font and Segoe UI have one:
           in the system font's a browser drew the charts and they were
           inside their boxes, Segoe UI's was not at hand
  MONO     Menlo Bold 17.0d1e1, DejaVu Sans Mono Bold, Courier New Bold
           5.00.2x, Liberation Mono Bold and SF Mono 21.0d1e1: one advance
           for every character

A font that is wider or taller than all of these is not covered: --covers
says for a font file whether it is inside the tables. Only the standard
library is used; the reader of font files below reads the tables cmap, head,
hhea, hmtx, name and OS/2 of TrueType and OpenType files and collections.
"""
import math
import struct
import sys

CHARACTERS = "".join(chr(code) for code in range(32, 127)) + "×→†‡"

# character: advance in thousandths of the font size
REGULAR = {
    " ": 352, "!": 401, '"': 460, "#": 838, "$": 637, "%": 1077, "&": 801, "'": 275, "(": 455,
    ")": 455, "*": 636, "+": 838, ",": 364, "-": 455, ".": 364, "/": 455, "0": 637, "1": 637,
    "2": 637, "3": 637, "4": 637, "5": 637, "6": 637, "7": 637, "8": 637, "9": 637, ":": 455,
    ";": 455, "<": 838, "=": 838, ">": 838, "?": 557, "@": 1016, "A": 685, "B": 687, "C": 723,
    "D": 771, "E": 667, "F": 611, "G": 778, "H": 752, "I": 421, "J": 552, "K": 693, "L": 558,
    "M": 908, "N": 760, "O": 788, "P": 667, "Q": 788, "R": 723, "S": 684, "T": 617, "U": 732,
    "V": 685, "W": 989, "X": 686, "Y": 667, "Z": 686, "[": 455, "\\": 455, "]": 455, "^": 838,
    "_": 636, "`": 636, "a": 613, "b": 635, "c": 550, "d": 635, "e": 616, "f": 386, "g": 635,
    "h": 634, "i": 278, "j": 345, "k": 592, "l": 278, "m": 975, "n": 634, "o": 612, "p": 635,
    "q": 635, "r": 427, "s": 521, "t": 402, "u": 634, "v": 592, "w": 819, "x": 592, "y": 592,
    "z": 526, "{": 637, "|": 551, "}": 637, "~": 838, "×": 838, "→": 1000, "†": 636,
    "‡": 636,
}
BOLD = {
    " ": 349, "!": 457, '"': 588, "#": 868, "$": 711, "%": 1272, "&": 873, "'": 333, "(": 544,
    ")": 544, "*": 711, "+": 868, ",": 380, "-": 480, ".": 380, "/": 690, "0": 711, "1": 711,
    "2": 711, "3": 711, "4": 711, "5": 711, "6": 711, "7": 711, "8": 711, "9": 711, ":": 403,
    ";": 403, "<": 868, "=": 868, ">": 868, "?": 617, "@": 1000, "A": 777, "B": 763, "C": 734,
    "D": 831, "E": 684, "F": 684, "G": 821, "H": 838, "I": 546, "J": 559, "K": 775, "L": 638,
    "M": 996, "N": 847, "O": 851, "P": 733, "Q": 851, "R": 783, "S": 721, "T": 683, "U": 813,
    "V": 774, "W": 1129, "X": 771, "Y": 737, "Z": 726, "[": 544, "\\": 690, "]": 544, "^": 868,
    "_": 711, "`": 711, "a": 675, "b": 716, "c": 593, "d": 716, "e": 679, "f": 436, "g": 716,
    "h": 713, "i": 343, "j": 403, "k": 671, "l": 343, "m": 1059, "n": 713, "o": 688, "p": 716,
    "q": 716, "r": 498, "s": 596, "t": 479, "u": 713, "v": 652, "w": 980, "x": 669, "y": 652,
    "z": 597, "{": 712, "|": 637, "}": 712, "~": 868, "×": 868, "→": 1000, "†": 711,
    "‡": 711,
}
MONO = 619
# The line, in thousandths of the font size: (above the baseline, below it).
LINE = {"regular": (1080, 293), "bold": (1069, 293), "mono": (967, 301)}
TABLES = {"regular": REGULAR, "bold": BOLD, "mono": {character: MONO for character in CHARACTERS}}


def table_of(family, weight):
    """Which table a text is drawn with: "regular", "bold" or "mono"; None for another family.

    family is a font-family list; it is judged by its last entry, the generic
    family. weight is a font-weight: "normal", "bold" or a number.
    """
    generic = family.split(",")[-1].strip().strip("'\"").lower()
    if generic == "monospace":
        return "mono"
    if generic != "sans-serif":
        return None
    weight = {"normal": "400", "bold": "700"}.get(str(weight).strip().lower(), str(weight).strip())
    try:
        return "bold" if float(weight) >= 600 else "regular"
    except ValueError:
        return None


def text_width(text, size, table="regular"):
    """The width of a text at a font size in the widest font.

    KeyError for a character that has no width in the table.
    """
    advances = TABLES[table]
    return sum(advances[character] for character in text) * size / 1000


def line_box(size, table="regular"):
    """(above the baseline, below it) of a line of text at a font size, in the tallest font."""
    above, below = LINE[table]
    return above * size / 1000, below * size / 1000


def wrapped(parts, size, room, table="regular"):
    """The parts of a text (sentences, clauses) on lines that are each at most `room` wide.

    A part goes behind the part before it where the line has room for both,
    else onto a line of its own; a part that is wider than the room is broken
    at its spaces. A word that is wider than the room keeps its line. A part
    may be a list of smaller parts: they stay together where one line has
    room for all of them.
    """
    flat = []
    for part in parts:
        if isinstance(part, str):
            flat.append(part)
        elif text_width(" ".join(part), size, table) <= room:
            flat.append(" ".join(part))
        else:
            flat += part
    lines = []
    for part in flat:
        whole = text_width(part, size, table) <= room
        for index, piece in enumerate([part] if whole else part.split()):
            # A part that has to be broken starts a line.
            behind = lines and (whole or index > 0)
            if behind and text_width(lines[-1] + " " + piece, size, table) <= room:
                lines[-1] += " " + piece
            else:
                lines.append(piece)
    return lines


# --- Font files


def tables_of(data, start):
    """{tag: (offset, length)} of the font that starts at an offset of a file."""
    count = struct.unpack_from(">H", data, start + 4)[0]
    found = {}
    for index in range(count):
        tag, _, offset, length = struct.unpack_from(">4sIII", data, start + 12 + 16 * index)
        found[tag.decode("latin-1")] = (offset, length)
    return found


def glyph_of(data, cmap):
    """{code point: glyph number} from the Unicode subtable of a cmap table (formats 4 and 12)."""
    count = struct.unpack_from(">H", data, cmap + 2)[0]
    subtables = {}
    for index in range(count):
        platform, encoding, offset = struct.unpack_from(">HHI", data, cmap + 4 + 8 * index)
        subtables[(platform, encoding)] = cmap + offset
    for key in ((3, 10), (0, 6), (0, 4), (3, 1), (0, 3), (0, 2), (0, 1), (0, 0)):
        if key in subtables:
            start = subtables[key]
            break
    else:
        raise ValueError("no Unicode cmap subtable")
    form = struct.unpack_from(">H", data, start)[0]
    glyphs = {}
    if form == 12:
        groups = struct.unpack_from(">I", data, start + 12)[0]
        for index in range(groups):
            first, last, glyph = struct.unpack_from(">III", data, start + 16 + 12 * index)
            for code in CHARACTERS:
                if first <= ord(code) <= last:
                    glyphs[ord(code)] = glyph + ord(code) - first
    elif form == 4:
        segments = struct.unpack_from(">H", data, start + 6)[0] // 2
        ends = struct.unpack_from(f">{segments}H", data, start + 14)
        starts = struct.unpack_from(f">{segments}H", data, start + 16 + 2 * segments)
        deltas = struct.unpack_from(f">{segments}H", data, start + 16 + 4 * segments)
        ranges_at = start + 16 + 6 * segments
        ranges = struct.unpack_from(f">{segments}H", data, ranges_at)
        for character in CHARACTERS:
            code = ord(character)
            for index in range(segments):
                if starts[index] <= code <= ends[index]:
                    if ranges[index] == 0:
                        glyph = (code + deltas[index]) & 0xFFFF
                    else:
                        at = ranges_at + 2 * index + ranges[index] + 2 * (code - starts[index])
                        glyph = struct.unpack_from(">H", data, at)[0]
                        if glyph:
                            glyph = (glyph + deltas[index]) & 0xFFFF
                    if glyph:
                        glyphs[code] = glyph
                    break
    else:
        raise ValueError(f"cmap subtable format {form}")
    return glyphs


def full_name(data, name):
    """The full name of a font from its name table, or ""."""
    count, strings = struct.unpack_from(">HH", data, name + 2)
    best, rank = "", 0
    for index in range(count):
        platform, _, language, identifier, length, offset = struct.unpack_from(
            ">HHHHHH", data, name + 6 + 12 * index)
        if identifier == 4:
            raw = data[name + strings + offset:name + strings + offset + length]
            text = raw.decode("utf-16-be" if platform in (0, 3) else "latin-1", "replace")
            # The English name of the Windows platform, else the Macintosh one, else any.
            mine = 3 if (platform, language) == (3, 0x409) else 2 if platform == 1 else 1
            if mine > rank:
                best, rank = text, mine
    return best


def measured(path):
    """What one font of a file measures: name, {character: advance}, above and below the baseline.

    path is a font file, or FILE#N for font number N of a collection (from
    0). The advances and the line are in thousandths of the font size; the
    line is the larger of the two pairs a browser may take (hhea and OS/2 win).
    """
    file, _, number = path.partition("#")
    with open(file, "rb") as handle:
        data = handle.read()
    start = 0
    if data[:4] == b"ttcf":
        count = struct.unpack_from(">I", data, 8)[0]
        offsets = struct.unpack_from(f">{count}I", data, 12)
        start = offsets[int(number or 0)]
    tables = tables_of(data, start)
    em = struct.unpack_from(">H", data, tables["head"][0] + 18)[0]
    ascent, descent = struct.unpack_from(">hh", data, tables["hhea"][0] + 4)
    metrics = struct.unpack_from(">H", data, tables["hhea"][0] + 34)[0]
    win = struct.unpack_from(">HH", data, tables["OS/2"][0] + 74)
    glyphs = glyph_of(data, tables["cmap"][0])
    advances = {}
    for character in CHARACTERS:
        glyph = glyphs.get(ord(character))
        if glyph is not None:
            at = tables["hmtx"][0] + 4 * min(glyph, metrics - 1)
            advances[character] = struct.unpack_from(">H", data, at)[0] * 1000 / em
    name = full_name(data, tables["name"][0]) if "name" in tables else ""
    return (name, advances, max(ascent, win[0]) * 1000 / em, max(-descent, win[1]) * 1000 / em)


def up(value):
    return math.ceil(value - 1e-9)


def main():
    arguments = sys.argv[1:]
    if (len(arguments) < 3 or arguments[0] not in ("--measure", "--covers")
            or arguments[1] not in TABLES):
        sys.exit(__doc__.split("\n\n")[1])
    mode, table, fonts = arguments[0], arguments[1], arguments[2:]
    widest, above, below = {}, 0, 0
    wider = []
    for font in fonts:
        name, advances, ascent, descent = measured(font)
        print(f"# {name or font}: {len(advances)} of {len(CHARACTERS)} characters, "
              f"line {up(ascent)} above and {up(descent)} below")
        for character, advance in advances.items():
            widest[character] = max(widest.get(character, 0), up(advance))
            if up(advance) > TABLES[table][character]:
                wider.append(f"{name or font}: {character!r} is {up(advance)} wide, the table "
                             f"has {TABLES[table][character]}")
        above, below = max(above, up(ascent)), max(below, up(descent))
        if up(ascent) > LINE[table][0] or up(descent) > LINE[table][1]:
            wider.append(f"{name or font}: its line is {up(ascent)} above and {up(descent)} below "
                         f"the baseline, the table has {LINE[table][0]} and {LINE[table][1]}")
    if mode == "--covers":
        if wider:
            sys.exit("\n".join(wider))
        print(f"inside the table {table}")
        return
    missing = [character for character in CHARACTERS if character not in widest]
    if missing:
        sys.exit(f"no font has {''.join(missing)!r}")
    print(f"line: ({above}, {below})")
    row = []
    for character in CHARACTERS:
        row.append(f"{character!r}: {widest[character]}".replace("'\"'", "'\"'"))
        if len(row) == 9 or character == CHARACTERS[-1]:
            print("    " + ", ".join(row) + ",")
            row = []


if __name__ == "__main__":
    main()
