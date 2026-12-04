#!/usr/bin/env python3
"""Every figure can be read: on a page of any colour, by a reader who does not see
every colour, in a wide font and on a narrow screen (ctest: bench.figures).

A figure is SVG files under docs/img, NAME-light.svg and NAME-dark.svg,
written by a tool. A page shows the one that matches the reader's colour
scheme, but either file is also seen on a page of the other colour: opened by
itself (GitHub puts an image file on a light checkerboard in its dark themes
too, a browser tab is white), in the image diff of a pull request, and in
viewers that ignore the sources of a <picture> element and show its <img>. So
each file carries its own background. For every SVG under docs/img:

  - the first element drawn is an opaque rectangle that covers the whole
    viewBox, its corners rounded by at most MAX_CORNER user units: the
    surface. It is light in NAME-light.svg and dark in NAME-dark.svg, no
    second rectangle covers it whole, and the image has the proportions of
    its viewBox, so that no band of the page is left beside it;
  - all text has a WCAG contrast ratio of at least 4.5:1 against the surface;
  - every mark, which is everything else that is drawn (bars, legend
    swatches), has at least 3:1 against it;
  - any two colours of marks are apart, for every pair of them and not only
    for neighbours: by at least SEPARATION as a reader with deuteranopia,
    protanopia or tritanopia sees them, and by at least NORMAL_SEPARATION
    for normal vision (separation: 100 times the distance in OKLab);
  - every series has a colour of its own. Two series in the very same
    colour are one colour of marks, and the rule above has no pair to
    compare; so a figure says which series it has. A figure with marks in
    more than one colour has a legend, a <g> element with the id "legend",
    and in it one key per series: a mark in the colour of the series. No two
    keys have the same colour, and the marks outside the legend have the
    colours of the keys, every one of them and no other;
  - nothing takes a colour from the page: no currentColor, no opacity below 1;
  - colours are written as #rrggbb, and the file has nothing this test cannot
    evaluate (a style sheet, in the file or named by a processing
    instruction, a gradient, an embedded image, a filter). Such a file
    fails; it is not skipped;
  - in the widest font the figure may be drawn with (tools/figure_text.py:
    as wide as Verdana and DejaVu Sans), no two texts overlap, no text lies
    on a mark, no rule (a grid line, an axis line, a tick) passes through a
    text, and every text ends at least EDGE user units inside the image.
    Where a text or a mark is cannot be said for everything (a rotated
    shape, a text on a path): such a file fails too.

Exempt from the two contrast rules and from the rule on pairs of colours, by
what they are and not by their colour:

  - grid lines, axis lines and ticks: a straight horizontal or vertical line
    with a stroke at most RULE_WIDTH user units wide. They are decoration;
    the figures write every value next to its mark;
  - the border of the surface, which is the stroke of that rectangle, as thin.

For every Markdown file: an image that is a file of the repository is one of
these figures and is shown through a <picture> element with a <source> for
the dark colour scheme, a <source> for the light one and an <img> with an alt
text. A reference to one variant alone fails. Sources may also depend on the
width of the screen ((min-width: Npx), (max-width: Npx)), so that a narrow
screen gets a figure of its own, NAME-narrow-light.svg and
NAME-narrow-dark.svg; then

  - on a screen NARROW_SCREEN CSS pixels wide, where GitHub's column is
    NARROW_COLUMN wide, the file the page shows has no text smaller than
    MIN_TEXT CSS pixels. A figure for wide screens alone fails this;
  - the first source of each colour scheme is the one for wide screens.
    GitHub rewrites the media condition of a source for a reader who has
    chosen a theme instead of following the system (its themed-picture
    element): the first source of that theme is then shown at every width;
  - no file is shown wider than it is. A source shows its file as wide as
    its width says, and without one as wide as the <img> says: a figure for
    narrow screens whose source has no width, or the width of the wide
    figure, is stretched to that. And a viewer that ignores the sources
    shows the file of the <img> as wide as the <img> says.

Images at other addresses (http) are not checked, except that a NAME-light or
NAME-dark file outside a <picture> fails wherever it is. The Markdown files
are those git tracks; in a tree that is not a git work tree, or where git
does not answer, those found in it (markdown_files).

The contrast ratio is computed here from the sRGB values (WCAG 2: relative
luminance), the separation of two colours in OKLab (Ottosson 2020) after the
simulation of Machado, Oliveira and Fernandes (2009) at full severity, and
the box of a text from the advance widths of tools/figure_text.py. Not
checked, because a rule for it would refuse good figures or because only a
rendering shows it:

  - which light and which dark colour the surface has, and whether it has a
    border and rounded corners;
  - whether text keeps to the text inks: text in the colour of a series
    passes where it has 4.5:1;
  - which series a mark belongs to. The legend says how many series there
    are and in which colours; the name beside a key is not read, and
    neither is the order of the bars of a group, which the figures keep to
    the order of the legend. And a figure whose marks have one colour and
    that has no legend passes: one series needs none, and two series in
    one colour without a legend cannot be told from it;
  - whether a file is what its tool writes: the test of that tool does that
    (bench.readme_chart, bench.comparator_table), not this one;
  - a rendering. The boxes are computed: a font wider than those that were
    measured, a renderer that places text differently, text under a rounded
    corner, and a path or a transformed shape that covers the surface pass;
  - the size of text on a screen between the narrow one and a wide one, and
    in pages that GitHub lays out differently.

Look at the files. Standard library only (and git, where there is one); the
made-up figures and pages at the end show that each rule can fail.
"""
import fnmatch
import itertools
import math
import os
import re
import shutil
import subprocess
import tempfile
import unittest
import urllib.parse
import xml.etree.ElementTree as ElementTree

import figure_text

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FIGURES = "docs/img"
TEXT_RATIO, MARK_RATIO = 4.5, 3.0
SEPARATION, NORMAL_SEPARATION = 8.0, 15.0   # 100 times a distance in OKLab
MAX_CORNER = 12.0   # user units
RULE_WIDTH = 1.0    # user units
EDGE = 8.0          # user units: how far inside the image every text ends
# A narrow screen, in CSS pixels, and the column GitHub gives a page there (measured on the
# hosted pages of this repository: 294 at 360, 324 at 390, 364 at 430); a wide one; the
# smallest text on the narrow one.
NARROW_SCREEN, NARROW_COLUMN, WIDE_SCREEN = 360, 294, 1280
MIN_TEXT = 8.0

LEGEND = "legend"   # the id of the <g> element with the keys of the series

NAMESPACE = "http://www.w3.org/2000/svg"
SVG = "{" + NAMESPACE + "}"
SHAPES = {"rect", "path", "circle", "ellipse", "line", "polyline", "polygon"}
TEXT = {"text", "tspan"}
NOT_DRAWN = {"title", "desc", "metadata"}
# What moves or reshapes text in a way this test does not follow: attributes of a <text> or
# a <tspan>, and properties that an element hands down, each with the values that change
# nothing.
TEXT_ATTRIBUTES = ("rotate", "textLength", "lengthAdjust", "dx", "dy", "baseline-shift",
                   "alignment-baseline")
TEXT_PROPERTIES = {
    "letter-spacing": ("normal", "0"), "word-spacing": ("normal", "0"),
    "writing-mode": ("horizontal-tb", "lr-tb", "lr"), "direction": ("ltr",),
    "font-stretch": ("normal", "100%"), "font-variant": ("normal",), "font-style": ("normal",),
    "font-size-adjust": ("none",), "dominant-baseline": ("auto", "alphabetic"),
}
INHERITED = ("fill", "stroke", "stroke-width", "font-size", "font-weight", "font-family",
             "text-anchor", *TEXT_PROPERTIES)
OPACITIES = ("opacity", "fill-opacity", "stroke-opacity")
NOT_EVALUATED = ("filter", "mask", "clip-path", "mix-blend-mode", "display", "visibility")
HEX = re.compile(r"#[0-9a-fA-F]{6}")
NUMBER = r"[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?"
# The path of one straight line: M x y, then V y, H x or L x y.
STRAIGHT = re.compile(rf"\s*[Mm]\s*({NUMBER})[\s,]*({NUMBER})\s*"
                      rf"(?:[VvHh]\s*{NUMBER}|([Ll])\s*({NUMBER})[\s,]*({NUMBER}))\s*")


def luminance(colour):
    """The relative luminance of the sRGB colour "#rrggbb" (WCAG 2)."""
    linear = []
    for index in (1, 3, 5):
        value = int(colour[index:index + 2], 16) / 255
        # WCAG 2.0 prints 0.03928 for this threshold and sRGB has 0.04045: no
        # 8-bit value lies between the two.
        linear.append(value / 12.92 if value <= 0.04045 else ((value + 0.055) / 1.055) ** 2.4)
    return 0.2126 * linear[0] + 0.7152 * linear[1] + 0.0722 * linear[2]


def contrast(first, second):
    """The WCAG contrast ratio of two colours "#rrggbb": 1 (the same) to 21 (black on white)."""
    lighter, darker = sorted((luminance(first), luminance(second)), reverse=True)
    return (lighter + 0.05) / (darker + 0.05)


# How a reader with a colour-vision deficiency sees a colour: the matrices of Machado,
# Oliveira and Fernandes (2009) for a severity of 1.0, applied to linear RGB.
DEFICIENCIES = {
    "protanopia": ((0.152286, 1.052583, -0.204868),
                   (0.114503, 0.786281, 0.099216),
                   (-0.003882, -0.048116, 1.051998)),
    "deuteranopia": ((0.367322, 0.860646, -0.227968),
                     (0.280085, 0.672501, 0.047413),
                     (-0.011820, 0.042940, 0.968881)),
    "tritanopia": ((1.255528, -0.076749, -0.178779),
                   (-0.078411, 0.930809, 0.147602),
                   (0.004733, 0.691367, 0.303900)),
}


def linear_rgb(colour):
    """The three linear components, 0 to 1, of the sRGB colour "#rrggbb"."""
    values = (int(colour[index:index + 2], 16) / 255 for index in (1, 3, 5))
    return [value / 12.92 if value <= 0.04045 else ((value + 0.055) / 1.055) ** 2.4
            for value in values]


def oklab(rgb):
    """The OKLab coordinates (L, a, b) of a colour given by its linear RGB components."""
    red, green, blue = rgb
    long = (0.4122214708 * red + 0.5363325363 * green + 0.0514459929 * blue) ** (1 / 3)
    medium = (0.2119034982 * red + 0.6806995451 * green + 0.1073969566 * blue) ** (1 / 3)
    short = (0.0883024619 * red + 0.2817188376 * green + 0.6299787005 * blue) ** (1 / 3)
    return (0.2104542553 * long + 0.7936177850 * medium - 0.0040720468 * short,
            1.9779984951 * long - 2.4285922050 * medium + 0.4505937099 * short,
            0.0259040371 * long + 0.7827717662 * medium - 0.8086757660 * short)


def separation(first, second, deficiency=None):
    """How far apart two colours "#rrggbb" are: 100 times their distance in OKLab.

    With a deficiency (a key of DEFICIENCIES): as a reader who has it sees the two.
    """
    seen = []
    for colour in (first, second):
        rgb = linear_rgb(colour)
        if deficiency is not None:
            rgb = [min(1.0, max(0.0, sum(row[index] * rgb[index] for index in range(3))))
                   for row in DEFICIENCIES[deficiency]]
        seen.append(oklab(rgb))
    return 100 * math.dist(*seen)


def short_of(value, limit, digits=1):
    """A value below its limit, written so that it reads as below it.

    With `digits` decimals where they show the difference, else with as many
    more as it takes: 7.97 where 8 is needed is "7.97", not "8.0".
    """
    while value < limit and digits < 9 and float(f"{value:.{digits}f}") >= limit:
        digits += 1
    return f"{value:.{digits}f}"


def alike(first, second):
    """Who cannot tell two colours of marks apart: a list of (who, separation, what is needed)."""
    found = []
    for deficiency in DEFICIENCIES:
        apart = separation(first, second, deficiency)
        if apart < SEPARATION:
            found.append((f"a reader with {deficiency}", apart, SEPARATION))
    apart = separation(first, second)
    if apart < NORMAL_SEPARATION:
        found.append(("a reader with normal colour vision", apart, NORMAL_SEPARATION))
    return found


# --- Where things are: boxes (left, top, right, bottom) in user units

IDENTITY = (1.0, 0.0, 0.0, 1.0, 0.0, 0.0)
COMMAND = re.compile(rf"([MmLlHhVvZzAaCcSsQqTt])|({NUMBER})")
ARGUMENTS = {"m": 2, "l": 2, "h": 1, "v": 1, "z": 0, "a": 7, "c": 6, "s": 4, "q": 4, "t": 2}


def combined(outer, inner):
    """The matrix that applies inner first and outer after it."""
    a, b, c, d, e, f = outer
    g, h, i, j, k, m = inner
    return (a * g + c * h, b * g + d * h, a * i + c * j, b * i + d * j,
            a * k + c * m + e, b * k + d * m + f)


def transform_of(text):
    """The matrix (a, b, c, d, e, f) of a transform attribute, or None if it is not followed.

    Followed: translate, scale and matrix. A rotation or a skew is not.
    """
    matrix = IDENTITY
    rest = text
    while rest.strip(" ,\t\n"):
        match = re.match(r"[\s,]*(translate|scale|matrix)\s*\(([^)]*)\)", rest)
        if match is None:
            return None
        try:
            values = [float(value) for value in match.group(2).replace(",", " ").split()]
        except ValueError:
            return None
        name = match.group(1)
        if name == "translate" and len(values) in (1, 2):
            step = (1.0, 0.0, 0.0, 1.0, values[0], values[1] if len(values) == 2 else 0.0)
        elif name == "scale" and len(values) in (1, 2):
            step = (values[0], 0.0, 0.0, values[-1], 0.0, 0.0)
        elif name == "matrix" and len(values) == 6:
            step = tuple(values)
        else:
            return None
        matrix = combined(matrix, step)
        rest = rest[match.end():]
    return matrix


def moved_box(box, matrix):
    """The box around a box after a transform."""
    left, top, right, bottom = box
    a, b, c, d, e, f = matrix
    xs = [a * x + c * y + e for x in (left, right) for y in (top, bottom)]
    ys = [b * x + d * y + f for x in (left, right) for y in (top, bottom)]
    return min(xs), min(ys), max(xs), max(ys)


def arc_points(x1, y1, rx, ry, large, sweep, x2, y2):
    """Points whose box is the box of an elliptical arc without rotation (SVG 1.1, F.6.5)."""
    points = [(x1, y1), (x2, y2)]
    rx, ry = abs(rx), abs(ry)
    if rx == 0 or ry == 0 or (x1, y1) == (x2, y2):
        return points
    dx, dy = (x1 - x2) / 2, (y1 - y2) / 2
    scale = dx * dx / (rx * rx) + dy * dy / (ry * ry)
    if scale > 1:
        rx, ry = rx * math.sqrt(scale), ry * math.sqrt(scale)
    above = rx * rx * ry * ry - rx * rx * dy * dy - ry * ry * dx * dx
    factor = math.sqrt(max(0.0, above / (rx * rx * dy * dy + ry * ry * dx * dx)))
    if bool(large) == bool(sweep):
        factor = -factor
    cx, cy = factor * rx * dy / ry, -factor * ry * dx / rx
    start = math.atan2((dy - cy) / ry, (dx - cx) / rx)
    turn = math.atan2((-dy - cy) / ry, (-dx - cx) / rx) - start
    if sweep and turn < 0:
        turn += 2 * math.pi
    elif not sweep and turn > 0:
        turn -= 2 * math.pi
    for quarter in range(-8, 9):        # where the arc is leftmost, topmost, ...
        angle = quarter * math.pi / 2
        if min(start, start + turn) < angle < max(start, start + turn):
            points.append((cx + (x1 + x2) / 2 + rx * math.cos(angle),
                           cy + (y1 + y2) / 2 + ry * math.sin(angle)))
    return points


def around(points):
    """The box around some points."""
    return (min(x for x, _ in points), min(y for _, y in points),
            max(x for x, _ in points), max(y for _, y in points))


def path_pieces(data):
    """The boxes around the pieces of a path, or None if it has something that is not followed.

    A piece is one line, arc or curve. Followed: M, L, H, V, Z, A without a
    rotation, C and Q, absolute and relative. The box of a line and of an arc
    is exact; that of a curve is the box around its control points, which
    contains it.
    """
    if re.sub(rf"[MmLlHhVvZzAaCcQq]|{NUMBER}|[\s,]+", "", data):
        return None
    commands, current = [], None
    for match in COMMAND.finditer(data):
        if match.group(1):
            current = (match.group(1), [])
            commands.append(current)
        elif current is None:
            return None
        else:
            current[1].append(float(match.group(2)))
    pieces, x, y, first = [], 0.0, 0.0, (0.0, 0.0)
    for letter, values in commands:
        kind, relative = letter.lower(), letter.islower()
        count = ARGUMENTS[kind]
        if count == 0:
            if values:
                return None
            if (x, y) != first:
                pieces.append(around([(x, y), first]))
            x, y = first
            continue
        if not values or len(values) % count:
            return None
        for index in range(0, len(values), count):
            group = values[index:index + count]
            points = [(x, y)]
            if kind == "h":
                points.append((x + group[0] if relative else group[0], y))
            elif kind == "v":
                points.append((x, y + group[0] if relative else group[0]))
            elif kind == "a":
                if group[2] != 0:
                    return None
                to = (x + group[5], y + group[6]) if relative else (group[5], group[6])
                points = arc_points(x, y, group[0], group[1], group[3], group[4], *to) + [to]
            else:       # m, l: one point; c, q: control points and the end point
                for at in range(0, count, 2):
                    points.append((x + group[at], y + group[at + 1]) if relative
                                  else (group[at], group[at + 1]))
            x, y = points[-1]
            if kind == "m" and index == 0:
                first = (x, y)      # a move draws nothing; what follows it are lines
            else:
                pieces.append(around(points))
    return pieces


def path_box(data):
    """The box around a path, or None if the path draws nothing or is not followed."""
    pieces = path_pieces(data)
    if not pieces:
        return None
    return (min(piece[0] for piece in pieces), min(piece[1] for piece in pieces),
            max(piece[2] for piece in pieces), max(piece[3] for piece in pieces))


def shape_box(tag, own):
    """The box around a shape as it is written (without its stroke and its transform), or None."""
    try:
        if tag == "rect":
            x, y = float(own.get("x", "0")), float(own.get("y", "0"))
            return x, y, x + float(own["width"]), y + float(own["height"])
        if tag == "circle":
            cx, cy, r = (float(own.get(key, "0")) for key in ("cx", "cy", "r"))
            return cx - r, cy - r, cx + r, cy + r
        if tag == "ellipse":
            cx, cy, rx, ry = (float(own.get(key, "0")) for key in ("cx", "cy", "rx", "ry"))
            return cx - rx, cy - ry, cx + rx, cy + ry
        if tag == "line":
            x1, y1, x2, y2 = (float(own.get(key, "0")) for key in ("x1", "y1", "x2", "y2"))
            return min(x1, x2), min(y1, y2), max(x1, x2), max(y1, y2)
        if tag in ("polyline", "polygon"):
            values = [float(value) for value in own.get("points", "").replace(",", " ").split()]
            if not values or len(values) % 2:
                return None
            return min(values[0::2]), min(values[1::2]), max(values[0::2]), max(values[1::2])
        if tag == "path":
            return path_box(own.get("d", ""))
    except (KeyError, ValueError):
        pass
    return None


def outline(tag, own):
    """The boxes around the pieces of the outline of a shape, or None: where its stroke is.

    A shape without a fill is drawn where its outline is, not in the whole of
    its box: a frame, or the line of a line chart. For a circle and an
    ellipse the whole box stands for the outline.
    """
    try:
        if tag == "path":
            return path_pieces(own.get("d", "")) or None
        if tag in ("polyline", "polygon"):
            values = [float(value) for value in own.get("points", "").replace(",", " ").split()]
            if len(values) < 4 or len(values) % 2:
                return None
            points = list(zip(values[0::2], values[1::2]))
            if tag == "polygon":
                points.append(points[0])
            return [around(pair) for pair in zip(points, points[1:])]
        box = shape_box(tag, own)
        if box is None or tag != "rect":
            return None if box is None else [box]
        left, top, right, bottom = box
        return [(left, top, right, top), (left, bottom, right, bottom),
                (left, top, left, bottom), (right, top, right, bottom)]
    except ValueError:
        return None


def overlap(first, second):
    """(width, height) of what two boxes share, or None: boxes that only touch do not overlap."""
    wide = min(first[2], second[2]) - max(first[0], second[0])
    high = min(first[3], second[3]) - max(first[1], second[1])
    return (wide, high) if wide > 1e-6 and high > 1e-6 else None


def properties(element):
    """The attributes of an element, with the declarations of its style attribute over them."""
    found = dict(element.attrib)
    for declaration in element.get("style", "").split(";"):
        name, colon, value = declaration.partition(":")
        if colon:
            found[name.strip()] = value.strip()
    return found


def is_straight(tag, own):
    """Whether a shape is one horizontal or vertical line."""
    try:
        if tag == "line":
            x1, y1, x2, y2 = (float(own.get(key, "0")) for key in ("x1", "y1", "x2", "y2"))
            return x1 == x2 or y1 == y2
        match = STRAIGHT.fullmatch(own.get("d", "")) if tag == "path" else None
        if match is None:
            return False
        if match.group(3) is None:          # V or H
            return True
        x, y, to_x, to_y = (float(match.group(index)) for index in (1, 2, 4, 5))
        if match.group(3) == "l":           # relative
            return to_x == 0 or to_y == 0
        return x == to_x or y == to_y
    except ValueError:
        return False


def local(element):
    """The name of an SVG element without its namespace; other elements keep theirs."""
    return element.tag[len(SVG):] if element.tag.startswith(SVG) else element.tag


def first_drawn(root):
    """The first child of an <svg> element that is drawn, or None: where the surface is."""
    return next((child for child in root if local(child) not in NOT_DRAWN), None)


def covers(own, half, view):
    """Whether a <rect> with these properties, its stroke `half` wide around it, covers a viewBox.

    KeyError or ValueError where x, y, width and height are not plain numbers.
    """
    left, top, width, height = view
    x, y = float(own.get("x", "0")), float(own.get("y", "0"))
    wide, high = float(own["width"]), float(own["height"])
    slack = 1e-9
    return (x - half <= left + slack and y - half <= top + slack
            and x + wide + half >= left + width - slack
            and y + high + half >= top + height - slack)


class Report:
    """What svg_report found in one SVG file."""

    def __init__(self):
        self.problems = []          # sentences: what keeps the file from being legible
        self.about_surface = []     # those of them that are about the surface
        self.surface = None         # the colour of the surface, "#rrggbb", where it has one
        self.text = set()           # the colours of its text
        self.marks = set()          # the colours of its marks
        self.faint_text = set()     # the colours of text below TEXT_RATIO against the surface
        self.faint_marks = set()    # the colours of marks below MARK_RATIO against it
        self.characters = 0         # how many characters of text were measured (no white space)
        self.shapes = 0             # how many shapes were looked at, the surface among them
        self.alike = set()          # the pairs of mark colours that some reader cannot tell apart
        self.legends = 0            # how many elements have the id of the legend
        self.keys = []              # the colours of each key of the legend: a tuple per key
        self.outside = set()        # the colours of the marks outside the legend
        self.texts = []             # (box, text) of every <text>, in the widest font
        self.mark_boxes = []        # (box, what it is) of every mark, or of each piece of one
        self.marked = 0             # how many marks there are
        self.rules = []             # (box, colour, line) of every grid line, axis line and tick
        self.smallest = None        # the smallest font size of a text, in user units
        self.view = None            # the viewBox: (left, top, width, height)
        self.width = None           # the width attribute of the image in pixels, where it has one


def drawn(element):
    """(characters of text without white space, shapes) in an element: what there is to measure.

    Counted from the parsed file alone, without the rules of svg_report, so that a test can
    compare the two.
    """
    tag = local(element)
    if tag in NOT_DRAWN:
        return 0, 0
    characters = len("".join((element.text or "").split())) if tag in TEXT else 0
    shapes = 1 if tag in SHAPES else 0
    for child in element:
        more = drawn(child)
        characters += more[0] + (len("".join((child.tail or "").split())) if tag in TEXT else 0)
        shapes += more[1]
    return characters, shapes


def svg_problems(text, name):
    """What keeps one SVG file from being legible on a page of any colour: a list of sentences."""
    return svg_report(text, name).problems


def svg_report(text, name):
    """The problems of one SVG file, its surface and the colours of its text and of its marks."""
    report = Report()
    problems = report.problems
    faint = {}      # text colour below TEXT_RATIO: the texts that have it
    untold = {}     # why a text cannot be placed: the texts it holds for

    def problem(sentence, about_surface=False):
        if f"{name}: {sentence}" not in problems:
            problems.append(f"{name}: {sentence}")
            if about_surface:
                report.about_surface.append(f"{name}: {sentence}")

    def paint(value, what, about_surface=False):
        """A paint as "#rrggbb", or None for "none"; anything else is a problem (and None)."""
        value = value.strip()
        if value == "none":
            return None
        if HEX.fullmatch(value):
            return value.lower()
        if value.lower() == "currentcolor":
            problem(f"{what} is currentColor: it takes its colour from the page", about_surface)
        else:
            problem(f"{what} is {value!r}: this test evaluates colours written as #rrggbb",
                    about_surface)
        return None

    def declared(tag, own, about_surface=False):
        """Report what an element declares that lets the page through or cannot be evaluated."""
        for key in OPACITIES:
            if key in own:
                try:
                    value = own[key].strip()
                    opaque = (float(value[:-1]) / 100 if value.endswith("%") else float(value)) == 1
                except ValueError:
                    opaque = False
                if not opaque:
                    problem(f"<{tag}> has {key} {own[key]!r}: what is behind it shows through",
                            about_surface)
        for key in NOT_EVALUATED:
            if key in own:
                problem(f"<{tag}> has {key} {own[key]!r}: this test does not evaluate it",
                        about_surface)

    def below(colour, surface, ratio):
        return colour is not None and surface is not None and contrast(colour, surface) < ratio

    def plain(characters):
        """The start of a text, in ASCII: a console without an arrow must not hide the report."""
        return characters[:40].encode("ascii", "backslashreplace").decode("ascii")

    def length(value):
        """A length in user units, written as a plain number with or without px; else None."""
        match = re.fullmatch(rf"\s*({NUMBER})(?:px)?\s*", value)
        return float(match.group(1)) if match else None

    def place(element, own, state, matrix, shown):
        """Record the box of a <text> in the widest font, or say why it cannot be told."""
        def unknown(why):
            untold.setdefault(why, []).append(shown)

        if matrix != IDENTITY:
            return unknown("is under a transform")
        for key in TEXT_ATTRIBUTES:
            if key in own:
                return unknown(f"has {key}")
        runs = [(element.text or "", state, 0.0)]       # characters, their properties, dx
        for child in element:
            mine = properties(child)
            if local(child) != "tspan" or len(child):
                return unknown("has more in it than plain <tspan> elements")
            for key in ("x", "y") + TEXT_ATTRIBUTES:
                if key in mine and key != "dx":
                    return unknown(f"has a <tspan> with {key}")
            dx = length(mine.get("dx", "0"))
            if dx is None:
                return unknown(f"has a <tspan> with dx {mine['dx']!r}")
            runs.append((child.text or "", {**state, **{key: mine[key] for key in INHERITED
                                                         if key in mine}}, dx))
            runs.append((child.tail or "", state, 0.0))
        for _, mine, _ in runs:
            for key, plain in TEXT_PROPERTIES.items():
                if mine.get(key, plain[0]).strip().lower() not in plain:
                    return unknown(f"has {key} {mine[key]!r}")
        x, y = length(own.get("x", "0")), length(own.get("y", "0"))
        if x is None or y is None:
            return unknown("has no x and y that are plain numbers")
        whole = re.sub(r"\s+", " ", "".join(characters for characters, _, _ in runs)).strip()
        wide = above = under = 0.0
        at = 0      # how much of the text without its outer white space has been placed
        for characters, mine, dx in runs:
            characters = re.sub(r"\s+", " ", characters)
            if at == 0:
                characters = characters.lstrip()
            characters = characters[:len(whole) - at]
            at += len(characters)
            size = length(mine["font-size"])
            if size is None or not size > 0:
                return unknown(f"has the font-size {mine['font-size']!r}")
            table = figure_text.table_of(mine["font-family"], mine["font-weight"])
            if table is None and figure_text.table_of(mine["font-family"], "400") is None:
                return unknown(f"has the font-family {mine['font-family']!r} "
                               "(tools/figure_text.py knows the widths of a stack that ends in "
                               "sans-serif or monospace)")
            if table is None:
                return unknown(f"has the font-weight {mine['font-weight']!r}")
            try:
                wide += figure_text.text_width(characters, size, table) + dx
            except KeyError as error:
                return unknown(f"has the character {ascii(error.args[0])} (tools/figure_text.py "
                               "has no width for it)")
            if characters:
                line = figure_text.line_box(size, table)
                above, under = max(above, line[0]), max(under, line[1])
                report.smallest = size if report.smallest is None else min(report.smallest, size)
        anchor = state["text-anchor"].strip()
        if anchor not in ("start", "middle", "end"):
            return unknown(f"has the text-anchor {anchor!r}")
        left = x - {"start": 0.0, "middle": wide / 2, "end": wide}[anchor]
        report.texts.append(((left, y - above, left + wide, y + under), f'"{shown}"'))
        return None

    def visit(element, inherited, surface, matrix, moved, keyed):
        tag = local(element)
        if tag in NOT_DRAWN:
            return
        if tag not in SHAPES and tag not in TEXT and tag != "g":
            problem(f"<{tag}> is not evaluated by this test")
            return
        own = properties(element)
        declared(tag, own)
        if own.get("id", "").strip() == LEGEND:
            report.legends += 1
            keyed = True        # the marks in it are the keys of the series
        state = {**inherited, **{key: own[key] for key in INHERITED if key in own}}
        if "transform" in own:
            step = transform_of(own["transform"])
            matrix = None if matrix is None or step is None else combined(matrix, step)
            moved = True
        if tag in TEXT:
            characters = (element.text or "") + "".join(child.tail or "" for child in element)
            characters = " ".join(characters.split())
            report.characters += len(characters.replace(" ", ""))
            if characters:
                shown = plain(characters)
                fill = paint(state["fill"], f'the fill of the text "{shown}"')
                if state["fill"].strip() == "none":
                    problem(f'the text "{shown}" has no fill')
                if state["stroke"].strip() != "none":
                    problem(f'the text "{shown}" has a stroke: this test does not evaluate '
                            "outlined text")
                if fill is not None:
                    report.text.add(fill)
                if below(fill, surface, TEXT_RATIO):
                    faint.setdefault(fill, []).append(shown)
            whole = " ".join("".join(element.itertext()).split())
            if tag == "text" and whole:
                place(element, own, state, matrix, plain(whole))
        elif tag in SHAPES:
            report.shapes += 1
            stroke = paint(state["stroke"], f"the stroke of a <{tag}>")
            try:
                wide = float(state["stroke-width"])
            except ValueError:
                problem(f"a <{tag}> has the stroke-width {state['stroke-width']!r}: not a number")
                wide = None
            half = wide / 2 if stroke is not None and wide else 0.0
            if (stroke is not None and wide is not None and wide <= RULE_WIDTH
                    and is_straight(tag, own)):
                # A grid line, an axis line or a tick: decoration, exempt from the contrast
                # rules. It may not pass through a text. Its stroke is half its width on
                # either side of the line and ends where the line ends.
                box = shape_box(tag, own)
                if box is None or matrix is None:
                    problem(f"a rule (<{tag}>, stroke {stroke}) is under a transform that this "
                            "test does not follow: it cannot tell where the rule is")
                else:
                    across = (half, 0.0) if box[0] == box[2] else (0.0, half)
                    report.rules.append((moved_box(
                        (box[0] - across[0], box[1] - across[1], box[2] + across[0],
                         box[3] + across[1]), matrix), stroke, moved_box(box, matrix)))
                return
            # A <line> has no interior; the fill of every other shape is drawn (black if unset).
            fill = None if tag == "line" else paint(state["fill"], f"the fill of a <{tag}>")
            # Where the mark is: the whole of its box if it is filled, else its outline.
            box = shape_box(tag, own)
            pieces = [box] if fill is not None else outline(tag, own)
            if box is None or pieces is None or matrix is None:
                pieces = None
            else:
                pieces = [moved_box((piece[0] - half, piece[1] - half, piece[2] + half,
                                     piece[3] + half), matrix) for piece in pieces]
            for colour, part in ((fill, "fill"), (stroke, "stroke")):
                if colour is not None:
                    report.marks.add(colour)
                if colour is not None and part == ("fill" if fill is not None else "stroke"):
                    report.marked += 1
                    if pieces is None:
                        problem(f"a mark (<{tag}>, {part} {colour}) has a shape or a transform "
                                "that this test does not follow: it cannot tell where the mark is")
                    else:
                        report.mark_boxes += [(piece, f"<{tag}>, {part} {colour}")
                                              for piece in pieces]
                if below(colour, surface, MARK_RATIO):
                    report.faint_marks.add(colour)
                    problem(f"a mark (<{tag}>, {part} {colour}) has "
                            f"{short_of(contrast(colour, surface), MARK_RATIO, 2)}:1 against the "
                            f"surface {surface}: marks need {MARK_RATIO:g}:1")
            # In the legend the mark is the key of a series; anywhere else it belongs to one.
            colours = tuple(dict.fromkeys(colour for colour in (fill, stroke)
                                          if colour is not None))
            if keyed:
                report.keys.append(colours)
            else:
                report.outside.update(colours)
            # A filled rectangle over the whole viewBox is what text and marks are seen
            # against, whatever the surface under it is. Only a <rect> as it is written is
            # followed: not a path, and not a shape that a transform moves.
            if tag == "rect" and fill is not None and not moved:
                try:
                    hides = covers(own, half, view)
                except (KeyError, ValueError):
                    hides = False
                if hides:
                    problem(f"a second <rect> (fill {fill}) covers the whole viewBox: it hides "
                            "the surface, and text and marks are measured against the surface")
            return
        for child in element:
            visit(child, state, surface, matrix, moved, keyed)

    def examples(found):
        """The first three of a list of sentences, and how many more there are."""
        more = f", and {len(found) - 3} more" if len(found) > 3 else ""
        return "; ".join(found[:3]) + more

    try:
        root = ElementTree.fromstring(text)
    except ElementTree.ParseError as error:
        problem(f"not well-formed XML ({error})")
        return report
    if root.tag != SVG + "svg":
        problem("the root element is not <svg> of the SVG namespace")
        return report
    try:
        view = left, top, width, height = tuple(
            float(value) for value in root.get("viewBox", "").replace(",", " ").split())
    except ValueError:
        problem("no viewBox of four numbers")
        return report
    if not (width > 0 and height > 0):
        problem(f"the viewBox ({left:g} {top:g} {width:g} {height:g}) has no area")
        return report
    # The parser drops processing instructions; one of them can name a style sheet.
    instruction = re.search(r"<\?(?!xml\s)([^\s?>]*)", text)
    if instruction:
        problem(f"the processing instruction <?{instruction.group(1)} ...?> is not evaluated by "
                "this test: a style sheet named there would repaint the figure")
    own = properties(root)
    declared("svg", own)
    # The image and its viewBox: with other proportions a band on two sides is not drawn
    # on, and the page shows there.
    if "preserveAspectRatio" in own:
        problem(f"<svg> has preserveAspectRatio {own['preserveAspectRatio']!r}: this test does "
                "not evaluate it")
    size = []
    for key in ("width", "height"):
        if key in own:
            match = re.fullmatch(rf"\s*({NUMBER})(?:px)?\s*", own[key])
            if match is None or not float(match.group(1)) > 0:
                problem(f"the {key} of the image is {own[key]!r}: this test evaluates a "
                        "positive number of pixels")
            else:
                size.append(float(match.group(1)))
    if len(size) == 2 and abs(size[0] * height - size[1] * width) > 1e-6 * size[0] * height:
        problem(f"the image is {size[0]:g} by {size[1]:g} and its viewBox {width:g} by "
                f"{height:g}: the proportions differ, and the bands left over beside the "
                "surface show the page")
    report.view = view
    if len(size) == 2 or (len(size) == 1 and "width" in own):
        report.width = size[0]
    # What an element has that says nothing itself: black, no stroke, the medium font size of
    # a browser, and no font family, which is a browser's own choice.
    state = {"fill": "#000000", "stroke": "none", "stroke-width": "1", "font-size": "16",
             "font-weight": "400", "font-family": "", "text-anchor": "start"}
    state.update({key: own[key] for key in INHERITED if key in own})

    # The surface: the first element that is drawn.
    first = first_drawn(root)
    surface = None
    if first is None or first.tag != SVG + "rect":
        first = None
        problem("no surface: the first element drawn must be an opaque <rect> that covers the "
                "whole viewBox, or the figure depends on the colour of the page", True)
    else:
        report.shapes += 1
        own = properties(first)
        declared("rect", own, True)
        mine = {**state, **{key: own[key] for key in INHERITED if key in own}}
        surface = paint(mine["fill"], "the fill of the surface", True)
        if mine["fill"].strip() == "none":
            problem("the surface (the first element drawn) has no fill", True)
        border = paint(mine["stroke"], "the border of the surface", True)
        try:
            half = float(mine["stroke-width"]) / 2 if border is not None else 0.0
            if 2 * half > RULE_WIDTH:
                problem(f"the border of the surface is {2 * half:g} wide, more than "
                        f"{RULE_WIDTH:g}: it is not the colour that text and marks are "
                        "measured against", True)
            whole = covers(own, half, view)
            radius = max(float(own.get("rx", own.get("ry", "0"))),
                         float(own.get("ry", own.get("rx", "0"))))
        except (KeyError, ValueError):
            problem("the surface needs x, y, width, height and rx as plain numbers", True)
        else:
            if "transform" in own:
                problem("the surface has a transform: this test does not evaluate it", True)
            if not whole:
                problem(f"the surface (x {float(own.get('x', '0')):g}, "
                        f"y {float(own.get('y', '0')):g}, {float(own['width']):g} by "
                        f"{float(own['height']):g}) does not cover the "
                        f"viewBox ({left:g} {top:g} {width:g} {height:g})", True)
            if radius > MAX_CORNER:
                problem(f"the corners of the surface are rounded by {radius:g}, more than "
                        f"{MAX_CORNER:g}: what is drawn there would lie on the page", True)
    report.surface = surface
    # Everything else. A first <rect> was judged as the surface, whatever it is.
    for child in root:
        if child is not first:
            visit(child, state, surface, IDENTITY, False, False)
    for colour, texts in faint.items():
        report.faint_text.add(colour)
        others = f" and {len(texts) - 1} more" if len(texts) > 1 else ""
        problem(f'text in {colour} ("{texts[0]}"{others}) has '
                f"{short_of(contrast(colour, surface), TEXT_RATIO, 2)}:1 against the surface "
                f"{surface}: text needs {TEXT_RATIO:g}:1")
    for why, texts in untold.items():
        others = f" (and {len(texts) - 1} more)" if len(texts) > 1 else ""
        problem(f'the text "{texts[0]}"{others} {why}: this test cannot tell where the text is')
    # Every two colours of marks, not only those of neighbours.
    for one, other in itertools.combinations(sorted(report.marks), 2):
        for who, apart, needed in alike(one, other):
            report.alike.add((one, other))
            problem(f"the marks in {one} and {other} are {short_of(apart, needed)} apart for "
                    f"{who} (100 times the distance in OKLab): every two colours of marks need "
                    f"{needed:g}")
    # The series. Two of them in the very same colour are one colour of marks, and the rule
    # above has no pair to compare: the legend says which series there are.
    keys = [colours[0] for colours in report.keys if len(colours) == 1]
    for colours in report.keys:
        if len(colours) > 1:
            problem(f"a key of the legend has the colours {' and '.join(colours)}: this test "
                    "evaluates a key in the one colour of its series")
    if report.legends > 1:
        problem(f'{report.legends} elements have the id "{LEGEND}": this test evaluates one '
                "legend")
    elif not report.legends:
        if len(report.marks) > 1:
            problem(f"the marks have {len(report.marks)} colours ({', '.join(sorted(report.marks))}"
                    f') and the figure has no legend: a <g id="{LEGEND}"> with one key per '
                    "series, a mark in the colour of the series. Without it this test cannot "
                    "tell two series in one colour from one series")
    else:
        for colour in sorted(set(keys)):
            if keys.count(colour) > 1:
                problem(f"{keys.count(colour)} keys of the legend are in {colour}: series in "
                        "one colour cannot be told apart by any reader. Every series needs a "
                        "colour of its own")
        for colour in sorted(report.outside - set(keys)):
            problem(f"the marks in {colour} have no key in the legend, whose keys are in "
                    f"{', '.join(keys) or 'no colour'}: a reader cannot tell which series they "
                    "belong to")
        for colour in sorted(set(keys) - report.outside):
            problem(f"the key in {colour} of the legend has no mark outside the legend: the "
                    "marks of its series are drawn in another colour, or not at all")
    # Where the texts are, in the widest font the figure may be drawn with.
    wide_font = "in a font as wide as Verdana"
    inside = (left + EDGE, top + EDGE, left + width - EDGE, top + height - EDGE)
    for box, shown in report.texts:
        beyond = max(inside[0] - box[0], inside[1] - box[1], box[2] - inside[2],
                     box[3] - inside[3])
        if beyond > 1e-6:
            where = (f"{short_of(EDGE - beyond, EDGE)} units inside" if beyond < EDGE
                     else f"{beyond - EDGE:.1f} units outside")
            problem(f"the text {shown} ends {where} the edge of the image {wide_font}: text "
                    f"needs {EDGE:g} units to the edge")
    found = []
    for (box, shown), (other, other_shown) in itertools.combinations(report.texts, 2):
        common = overlap(box, other)
        if common:
            found.append(f"{shown} and {other_shown} (by {common[0]:.1f} by {common[1]:.1f} units)")
    if found:
        problem(f"{len(found)} pairs of texts overlap {wide_font}: {examples(found)}")
    found = []
    for box, shown in report.texts:
        for other, mark in report.mark_boxes:
            common = overlap(box, other)
            if common:
                found.append(f"{shown} on a mark ({mark}; by {common[0]:.1f} by {common[1]:.1f} "
                             "units)")
    if found:
        problem(f"{len(found)} times a text lies on a mark {wide_font}: {examples(found)}")
    found = []
    for box, shown in report.texts:
        for other, colour, line in report.rules:
            if overlap(box, other):
                found.append(f"{shown} and the rule in {colour} from ({line[0]:g}, {line[1]:g}) "
                             f"to ({line[2]:g}, {line[3]:g})")
    if found:
        problem(f"{len(found)} times a rule passes through a text {wide_font}: {examples(found)}")
    return report


VARIANT = re.compile(r"(.+)-(light|dark)\.svg")


def figure_problems(root):
    """(problems, number of files) of the figures under docs/img of a tree."""
    directory = os.path.join(root, *FIGURES.split("/"))
    names = []
    for folder, folders, files in os.walk(directory):
        folders.sort()
        for file in sorted(files):
            if not file.startswith("."):
                path = os.path.relpath(os.path.join(folder, file), root)
                names.append(path.replace(os.sep, "/"))
    problems = []
    for name in names:
        match = VARIANT.fullmatch(name)
        if match is None:
            problems.append(f"{name}: not NAME-light.svg or NAME-dark.svg. A figure is such a "
                            "pair of SVG files; this test cannot check anything else")
            continue
        variant = match.group(2)
        other = f"{match.group(1)}-{'dark' if variant == 'light' else 'light'}.svg"
        if other not in names:
            problems.append(f"{name}: the other variant, {other}, is missing")
        with open(os.path.join(root, *name.split("/")), encoding="utf-8") as file:
            report = svg_report(file.read(), name)
        problems += report.problems
        # The two files of a figure are a light and a dark one: a surface is light where
        # black has more contrast against it than white.
        if report.surface is not None:
            black, white = (contrast(report.surface, ink) for ink in ("#000000", "#ffffff"))
            if (variant == "light") != (black > white):
                found = "light" if black > white else "dark"
                problems.append(
                    f"{name}: its surface {report.surface} is {found} ({black:.1f}:1 against "
                    f"black, {white:.1f}:1 against white): the {variant} variant needs a "
                    f"{variant} surface")
    return problems, len(names)


def tracked_files(root):
    """The files of a tree that git tracks, as paths from its root, or None.

    None where git cannot say: the tree is not the top of a git work tree (a
    copy of the sources, the made-up trees of this test), git is not
    installed, or it fails or does not answer in a minute.
    """
    if not os.path.exists(os.path.join(root, ".git")):
        return None
    try:
        listed = subprocess.run(["git", "-C", root, "ls-files", "-z"], stdout=subprocess.PIPE,
                                stderr=subprocess.DEVNULL, timeout=60)
    except (OSError, subprocess.TimeoutExpired):
        return None
    if listed.returncode != 0:
        return None
    return [name for name in listed.stdout.decode("utf-8", "surrogateescape").split("\0") if name]


def markdown_files(root):
    """The Markdown files of a tree, as paths from its root with forward slashes.

    In a git work tree: those git tracks, so that a directory of somebody
    else's files that lies in the tree is not read. A new page is read once
    it is added (git add). Elsewhere (tracked_files says where) the tree is
    searched, without its build trees (a directory with a CMakeCache.txt),
    its hidden directories other than .github, and the top-level directories
    that its .gitignore names (/out/, /build*/).
    """
    tracked = tracked_files(root)
    if tracked is not None:
        return sorted(name for name in tracked if name.lower().endswith(".md")
                      and os.path.isfile(os.path.join(root, *name.split("/"))))
    ignored = []
    try:
        with open(os.path.join(root, ".gitignore"), encoding="utf-8") as file:
            for line in file:
                match = re.fullmatch(r"/([^/\s]+)/", line.strip())
                if match:
                    ignored.append(match.group(1))
    except FileNotFoundError:
        pass
    found = []
    for folder, folders, files in os.walk(root):
        folders[:] = sorted(
            name for name in folders
            if (not name.startswith(".") or name == ".github")
            and not os.path.isfile(os.path.join(folder, name, "CMakeCache.txt"))
            and not (folder == root and any(fnmatch.fnmatch(name, pattern) for pattern in ignored)))
        for file in sorted(files):
            if file.lower().endswith(".md"):
                path = os.path.relpath(os.path.join(folder, file), root)
                found.append(path.replace(os.sep, "/"))
    return sorted(found)


IMAGE_SUFFIXES = (".svg", ".png", ".jpg", ".jpeg", ".gif", ".webp", ".avif", ".bmp")
ATTRIBUTE = re.compile(r"""([A-Za-z_:][-A-Za-z0-9_:.]*)\s*=\s*(?:"([^"]*)"|'([^']*)'|([^\s"'>]+))""")
SCHEME = re.compile(r"\(\s*prefers-color-scheme\s*:\s*(dark|light)\s*\)", re.I)
CONDITION = re.compile(r"\(\s*(prefers-color-scheme|min-width|max-width)\s*:\s*([^()]*?)\s*\)",
                       re.I)


def media_of(text):
    """What a media attribute asks for: {"scheme": .., "min-width": .., "max-width": ..}, or None.

    Followed: conditions on the colour scheme and on the width of the screen
    in px, joined by "and". None for anything else (a list with commas, not,
    another feature, another unit): this test cannot say when it holds.
    """
    asked = {}
    for part in re.split(r"\s+and\s+", text.strip(), flags=re.I):
        match = CONDITION.fullmatch(part)
        if match is None:
            return None
        feature, value = match.group(1).lower(), match.group(2).lower()
        if feature == "prefers-color-scheme":
            if value not in ("dark", "light") or "scheme" in asked:
                return None
            asked["scheme"] = value
        else:
            pixels = re.fullmatch(rf"({NUMBER})px", value)
            if pixels is None or feature in asked:
                return None
            asked[feature] = float(pixels.group(1))
    return asked


def holds(asked, scheme, screen):
    """Whether a media condition of media_of holds for a colour scheme and a screen width in px."""
    return (asked.get("scheme", scheme) == scheme
            and asked.get("min-width", screen) <= screen <= asked.get("max-width", screen))
ELSEWHERE = re.compile(r"[A-Za-z][A-Za-z0-9+.-]*:|//")


def blank(match):
    """The matched text with everything but its line breaks replaced by spaces."""
    return re.sub(r"[^\n]", " ", match.group(0))


CODE_SPAN = re.compile(r"`+[^`\n]+`+")
# The first line of a list item or of a footnote: an indented line under it belongs to it.
ITEM = re.compile(r"\s*(?:[-*+]|\d{1,9}[.)])(?:\s|$)|\s{0,3}\[\^[^\]]+\]:")
# The elements whose text a blank line does not end.
LITERAL = re.compile(r"<(pre|script|style|textarea)\b", re.I)


def rendered(text):
    """A Markdown text without its comments, code blocks and code spans; line numbers stay.

    An indented code block is taken out only where it certainly is one: lines
    indented by four columns or more after a blank line, outside a list and a
    footnote (an indented line there is a paragraph of the item) and outside
    <pre>, <script>, <style> and <textarea>. Where that is in doubt the lines
    stay, and an image in them counts as a reference.
    """
    text = re.sub(r"<!--.*?-->", blank, text, flags=re.S)
    lines, fence = [], None
    before = "blank"    # the line before: "blank", "code" (indented code) or "other"
    listed = False      # inside a list or a footnote
    literal = None      # the element of LITERAL that is open
    for line in text.split("\n"):
        marker = re.match(r" {0,3}(`{3,}|~{3,})", line)
        if fence is None and marker:
            fence = marker.group(1)
            line, before = "", "other"
        elif fence is not None:
            if marker and marker.group(1).startswith(fence) and not line.strip().strip(fence[0]):
                fence = None
            line, before = "", "other"
        elif not line.strip():
            before = "blank"
        elif literal is not None:
            if re.search(rf"</{literal}\s*>", line, re.I):
                literal = None
            before = "other"
        else:
            spaces = line.expandtabs(4)
            indent = len(spaces) - len(spaces.lstrip(" "))
            if indent >= 4 and before != "other" and not listed:
                line, before = "", "code"
            else:
                if ITEM.match(line):
                    listed = True
                elif before == "blank" and indent < 2:
                    listed = False      # a paragraph at the margin ends the list
                shown = CODE_SPAN.sub("", line)
                opened = None
                for opened in LITERAL.finditer(shown):
                    pass
                if opened and not re.search(rf"</{opened.group(1)}\s*>", shown[opened.end():],
                                            re.I):
                    literal = opened.group(1)
                before = "other"
        lines.append(line)
    return CODE_SPAN.sub(blank, "\n".join(lines))


def attributes(tag):
    """The attributes written in an HTML tag, names in lower case."""
    return {match.group(1).lower(): next(value for value in match.groups()[1:] if value is not None)
            for match in ATTRIBUTE.finditer(tag)}


def address_path(address):
    """An address without its query and fragment."""
    return urllib.parse.unquote(re.split(r"[?#]", address.strip())[0])


def markdown_problems(root):
    """(problems, number of <picture> elements) of the Markdown files of a tree."""
    figures = os.path.join(os.path.abspath(root), *FIGURES.split("/"))
    problems, pictures = [], 0

    def not_a_figure(page, address):
        """Whether an address in a page names a file of the tree that is not under docs/img."""
        if ELSEWHERE.match(address):
            return False
        file = figure_file(page, address)
        return not (os.path.isfile(file) and os.path.commonpath([file, figures]) == figures)

    def figure_file(page, address):
        """The file of the tree that an address in a page names."""
        path = address_path(address)
        base = root if path.startswith("/") else os.path.dirname(os.path.join(root, page))
        return os.path.abspath(os.path.join(base, path.lstrip("/")))

    def picture_problems(block, page, figure_file):
        """What is wrong with one <picture> of a page: sentences that continue "the <picture>"."""
        found = []
        sources = []        # (what its media asks for, its attributes), in the order written
        for tag in re.finditer(r"<source\b([^>]*)>", block, re.I):
            own = attributes(tag.group(1))
            asked = media_of(own.get("media", ""))
            if asked is None:
                found.append(f" has a <source> with the media condition {own.get('media', '')!r}: "
                             "this test follows prefers-color-scheme, min-width and max-width in "
                             "px, joined by \"and\"")
            elif "scheme" in asked:
                sources.append((asked, own))
        images = [attributes(tag.group(1)) for tag in re.finditer(r"<img\b([^>]*)>", block, re.I)]
        shown_at = {}       # (scheme, screen): the attributes of the source shown there
        names = {}          # screen: the names of the figures its sources show, without -SCHEME.svg
        judged = []         # the sources whose address has been looked at
        for scheme in ("dark", "light"):
            mine = [own for asked, own in sources if asked["scheme"] == scheme]
            if not mine:
                found.append(f" has no <source> for (prefers-color-scheme: {scheme})")
                continue
            for screen in (WIDE_SCREEN, NARROW_SCREEN):
                own = next((own for asked, own in sources
                            if asked["scheme"] == scheme and holds(asked, scheme, screen)), None)
                if own is None:
                    found.append(f" has no <source> for (prefers-color-scheme: {scheme}) on a "
                                 f"screen {screen} px wide")
                    continue
                shown_at[(scheme, screen)] = own
                address = own.get("srcset", "").strip()
                match = re.fullmatch(rf"(.+)-{scheme}\.svg", address_path(address))
                if match is not None:
                    names.setdefault(screen, set()).add(match.group(1))
                if any(own is other for other in judged):
                    continue
                judged.append(own)
                if match is None:
                    found.append(f": the source for the {scheme} scheme is {address!r}, not one "
                                 f"file NAME-{scheme}.svg")
                elif not_a_figure(page, address):
                    found.append(f": {address!r} is not a file under {FIGURES}")
            # GitHub's themed-picture element: for a reader who has chosen a theme it rewrites
            # the media of every source of that theme to a condition that always holds, so the
            # first one written is shown at every width.
            if (scheme, WIDE_SCREEN) in shown_at and mine[0] is not shown_at[(scheme, WIDE_SCREEN)]:
                found.append(
                    f": its first <source> for the {scheme} scheme ({mine[0].get('srcset', '')!r}) "
                    "is not the one for a wide screen. GitHub shows the first source of a theme "
                    "at every width to a reader who has chosen that theme: write the sources "
                    "for wide screens first, with (min-width: ...), and those for narrow "
                    "screens after them")
        for screen in (WIDE_SCREEN, NARROW_SCREEN):
            if len(names.get(screen, ())) > 1:
                found.append(": its two sources are not the two variants of one figure (on a "
                             f"screen {screen} px wide: {' and '.join(sorted(names[screen]))})")
                break
        if len(images) != 1:
            found.append(f" has {len(images)} <img> elements: it needs one")
            return found
        if not images[0].get("alt", "").strip():
            found.append(": its <img> has no alt text")
        shown = images[0].get("src", "").strip()
        addresses = {own.get("srcset", "").strip() for _, own in sources}
        if len(shown_at) == 4 and shown not in addresses:
            found.append(f": its <img> shows {shown!r}, which is not one of its sources")
        reports = {}        # address: the report of the figure it names

        def figure(address):
            """The report of the figure file that an address names, or None if it names none."""
            if address not in reports:
                reports[address] = None
                if not (ELSEWHERE.match(address) or not_a_figure(page, address)
                        or not address_path(address).lower().endswith(".svg")):
                    with open(figure_file(page, address), encoding="utf-8") as handle:
                        reports[address] = svg_report(handle.read(), address)
            return reports[address]

        def pixels(said):
            """A width attribute as a positive number of pixels, or None."""
            match = None if said is None else re.fullmatch(rf"\s*({NUMBER})(?:px)?\s*", str(said))
            return float(match.group(1)) if match and float(match.group(1)) > 0 else None

        # No file is shown wider than it is. A source shows its file as wide as its width
        # says and, without one, as wide as the <img> says: a figure for narrow screens would
        # be stretched to the width of the wide one.
        for own in judged:
            address = own.get("srcset", "").strip()
            report = figure(address)
            said = own.get("width", images[0].get("width"))
            if report is None or said is None:
                continue
            wide = pixels(said)
            if wide is None:
                found.append(f": the width {said!r} of {address!r}: this test evaluates a "
                             "positive number of pixels")
            elif report.width is not None and wide > report.width + 1e-9:
                found.append(
                    f": {address!r} is {report.width:g} px wide and its <source> "
                    + (f"says {wide:g}: the page stretches it to that" if "width" in own else
                       f"has no width: the page stretches it to the {wide:g} px of the <img>")
                    + " where the column is wider than the figure. Give the <source> the width "
                    "of its file")
        # A viewer that ignores the sources shows the file of the <img>, as wide as it says.
        said = images[0].get("width")
        wide, report = pixels(said), figure(shown)
        if said is not None and wide is None:
            if all("width" in own for own in judged):   # else it is reported above
                found.append(f": the width {said!r} of its <img>: this test evaluates a positive "
                             "number of pixels")
        elif (wide is not None and report is not None and report.width is not None
              and wide > report.width + 1e-9):
            found.append(
                f": its <img> is {wide:g} px wide and shows {shown!r}, which is "
                f"{report.width:g} px wide: a viewer that ignores the sources stretches the "
                "figure to the width of the <img>. Let the <img> show a file that is as wide as "
                "the <img> says")
        # The size of text on a narrow screen: the file shown there, as wide as its source,
        # the <img> or the file itself says, and no wider than the column.
        for scheme in ("dark", "light"):
            own = shown_at.get((scheme, NARROW_SCREEN))
            address = "" if own is None else own.get("srcset", "").strip()
            if own is None or not address_path(address).endswith(f"-{scheme}.svg"):
                continue
            report = figure(address)
            if report is None or report.smallest is None:
                continue
            said = next((value for value in (own.get("width"), images[0].get("width"))
                         if value is not None), report.width)
            if pixels(said) is None:
                continue
            wide = min(pixels(said), NARROW_COLUMN)
            high = report.smallest * wide / report.view[2]
            if high < MIN_TEXT - 1e-9:
                found.append(
                    f": on a screen {NARROW_SCREEN} px wide it shows {address!r} {wide:g} px "
                    f"wide, and the smallest text of that file is {short_of(high, MIN_TEXT)} px "
                    f"high there: text needs {MIN_TEXT:g} px. Give the figure a variant for "
                    "narrow screens and the <picture> a <source> for it after the others, the "
                    "others with (min-width: ...)")
        return found

    for page in markdown_files(root):
        with open(os.path.join(root, *page.split("/")), encoding="utf-8") as file:
            text = rendered(file.read())

        def line_of(position):
            return f"{page}:{text.count(chr(10), 0, position) + 1}"

        # The <picture> elements.
        for block in re.finditer(r"<picture\b[^>]*>.*?</picture\s*>", text, re.S | re.I):
            pictures += 1
            for problem in picture_problems(block.group(0), page, figure_file):
                problems.append(f"{line_of(block.start())}: the <picture>{problem}")
        outside = re.sub(r"<picture\b[^>]*>.*?</picture\s*>", blank, text, flags=re.S | re.I)

        # Every other image: <img>, ![alt](address), ![alt][label] with [label]: address.
        references = [(tag.start(), attributes(tag.group(1)).get("src", ""))
                      for tag in re.finditer(r"<img\b([^>]*)>", outside, re.I)]
        references += [(match.start(), match.group(1)) for match in
                       re.finditer(r"!\[[^\]]*\]\(\s*<?([^)\s>]+)", outside)]
        labels = {match.group(1).strip().lower(): match.group(2) for match in
                  re.finditer(r"^ {0,3}\[([^\]]+)\]:\s*<?([^\s>]+)", outside, re.M)}
        for match in re.finditer(r"!\[([^\]]*)\](?:\[([^\]]*)\])?(?!\()", outside):
            label = (match.group(2) or match.group(1)).strip().lower()
            if label in labels:
                references.append((match.start(), labels[label]))
        for position, address in sorted(references):
            path = address_path(address)
            if re.search(r"-(light|dark)\.[A-Za-z0-9]+$", path):
                problems.append(
                    f"{line_of(position)}: {address!r} is one variant of a figure, alone: on a "
                    "page of the other colour scheme the reader gets the wrong one. Show it "
                    "through a <picture> with a <source> for the dark and one for the light scheme")
            elif (not ELSEWHERE.match(address) and path.lower().endswith(IMAGE_SUFFIXES)):
                problems.append(
                    f"{line_of(position)}: {address!r} is an image of the repository that is not "
                    f"a figure: a figure is NAME-light.svg and NAME-dark.svg under {FIGURES}, "
                    "shown through a <picture>")
    return problems, pictures


# --- The repository


class Repository(unittest.TestCase):
    """The figures and the pages of this repository keep the rule."""

    def committed(self):
        """{file name: text} of the committed figures; skips the test if they have problems."""
        problems, _ = figure_problems(ROOT)
        if problems:
            self.skipTest("the committed figures have problems: the other test lists them")
        directory = os.path.join(ROOT, *FIGURES.split("/"))
        texts = {}
        for name in sorted(os.listdir(directory)):
            if name.endswith(".svg"):
                with open(os.path.join(directory, name), encoding="utf-8") as file:
                    texts[name] = file.read()
        return texts

    def test_every_figure_is_legible_on_its_own_surface(self):
        problems, files = figure_problems(ROOT)
        self.assertGreater(files, 0, f"no figure found under {FIGURES}: nothing was checked")
        if problems:
            self.fail("\n" + "\n".join(problems))
        print(f"{files} files under {FIGURES} checked")

    def test_every_page_shows_figures_through_a_picture_with_both_sources(self):
        problems, pictures = markdown_problems(ROOT)
        pages = markdown_files(ROOT)
        self.assertIn("README.md", pages)
        self.assertIn("docs/benchmarking.md", pages)
        self.assertGreater(pictures, 0, "no <picture> element found: nothing was checked")
        if problems:
            self.fail("\n" + "\n".join(problems))
        how = ("those git tracks" if tracked_files(ROOT) is not None
               else "those found in the tree: git does not list it")
        print(f"{pictures} <picture> elements in {len(pages)} Markdown files checked ({how})")

    # The controls below hold for every figure that keeps the rules, whatever it draws and
    # however it writes its colours: they change the parsed file, not its text.

    def test_a_committed_figure_without_its_surface_fails(self):
        """Refuse each committed figure when its surface is taken out.

        What is drawn first then cannot pass for a surface: a filled <rect>
        over the whole viewBox would have been refused in the figure as it
        is, as a second one.
        """
        for name, text in self.committed().items():
            root = ElementTree.fromstring(text)
            root.remove(first_drawn(root))
            report = svg_report(ElementTree.tostring(root, encoding="unicode"), name)
            self.assertTrue(report.about_surface,
                            f"{name}: without its surface nothing is reported about the "
                            f"surface. Reported: {report.problems}")

    def test_a_committed_figure_on_a_surface_of_one_of_its_colours_fails(self):
        """Refuse each committed figure when its surface has the colour of its text or of a mark.

        First: the rules have measured all of the text and every shape of the
        file, counted here without them.
        """
        checked = 0
        for name, text in self.committed().items():
            own = svg_report(text, name)
            self.assertEqual((own.characters, own.shapes), drawn(ElementTree.fromstring(text)),
                             f"{name}: (characters of text, shapes) that the rules measured, "
                             "and that the file has")
            for colours, faint in ((own.text, "faint_text"), (own.marks, "faint_marks")):
                for colour in sorted(colours):
                    report = svg_report(repainted(text, colour), name)
                    self.assertEqual(report.surface, colour, name)
                    self.assertIn(colour, getattr(report, faint),
                                  f"{name}: on a surface in {colour}, which is the colour of "
                                  f"some of its {faint[6:]}, that is not reported. Reported: "
                                  f"{report.problems}")
                    checked += 1
        self.assertGreater(checked, 0, "the committed figures have no text and no marks: "
                                       "nothing was checked")

    def test_a_committed_figure_with_two_series_in_nearly_one_colour_fails(self):
        """Refuse each committed figure when one of its series takes the colour next to another's.

        First: every text and every mark of the file has a box, so that the
        rules on what collides have looked at all of it.
        """
        checked = 0
        for name, text in self.committed().items():
            own = svg_report(text, name)
            root = ElementTree.fromstring(text)
            self.assertEqual(len(own.texts), sum(1 for element in root.iter(SVG + "text")
                                                 if "".join(element.itertext()).strip()), name)
            # The surface is a shape and neither a mark nor a rule.
            self.assertEqual(own.marked + len(own.rules) + 1, own.shapes, name)
            self.assertGreaterEqual(len(own.mark_boxes), own.marked, name)
            marks = sorted(own.marks)
            if len(marks) < 2:
                continue
            # The second colour of the file, with its blue one step off, in the place of the first.
            blue = int(marks[1][5:], 16)
            twin = marks[1][:5] + f"{blue - 1 if blue else blue + 1:02x}"
            for element in root.iter():
                for key, value in list(element.attrib.items()):
                    if marks[0] in value.lower():
                        element.set(key, value.lower().replace(marks[0], twin))
            report = svg_report(ElementTree.tostring(root, encoding="unicode"), name)
            self.assertIn(tuple(sorted((marks[1], twin))), report.alike,
                          f"{name}: with {marks[0]} repainted in {twin}, next to {marks[1]}, "
                          f"the two are not reported as alike. Reported: {report.problems}")
            checked += 1
        self.assertGreater(checked, 0, "no committed figure has two colours of marks: nothing "
                                       "was checked")

    def test_a_committed_figure_in_larger_text_fails(self):
        """Refuse each committed figure when its text is half as large again: it has no room."""
        for name, text in self.committed().items():
            root = ElementTree.fromstring(text)
            for element in root.iter():
                if "font-size" in element.attrib:
                    element.set("font-size", f"{1.5 * float(element.get('font-size')):g}")
            report = svg_report(ElementTree.tostring(root, encoding="unicode"), name)
            self.assertTrue(any("in a font as wide as Verdana" in problem
                                for problem in report.problems),
                            f"{name}: with its text half as large again nothing collides and "
                            f"nothing leaves the image. Reported: {report.problems}")

    def test_a_committed_figure_with_a_rule_through_a_text_fails(self):
        """Refuse each committed figure when a grid line is drawn through its first text."""
        for name, text in self.committed().items():
            own = svg_report(text, name)
            self.assertTrue(own.texts, name)
            left, top, right, bottom = own.texts[0][0]
            root = ElementTree.fromstring(text)
            rule = ElementTree.SubElement(root, SVG + "path")
            rule.set("d", f"M{(left + right) / 2:g} {top - 5:g}V{bottom + 5:g}")
            rule.set("stroke", "#c2c2c2")
            report = svg_report(ElementTree.tostring(root, encoding="unicode"), name)
            self.assertTrue(any("a rule passes through a text" in problem
                                for problem in report.problems),
                            f"{name}: a rule through {own.texts[0][1]} is not reported. "
                            f"Reported: {report.problems}")

    def test_a_committed_figure_with_two_series_in_one_colour_fails(self):
        """Refuse each committed figure when two of its series are in the very same colour.

        For every two colours of its marks: the second repainted in the first,
        its key in the legend and its marks. First: the legend has one key
        for each colour of marks.
        """
        checked = 0
        for name, text in self.committed().items():
            own = svg_report(text, name)
            marks = sorted(own.marks)
            if len(marks) < 2:
                continue
            self.assertEqual(sorted(own.keys), [(colour,) for colour in marks], name)
            for first, second in itertools.combinations(marks, 2):
                root = ElementTree.fromstring(text)
                for element in root.iter():
                    for key, value in list(element.attrib.items()):
                        if second in value.lower():
                            element.set(key, value.lower().replace(second, first))
                report = svg_report(ElementTree.tostring(root, encoding="unicode"), name)
                self.assertEqual(sorted(report.marks), [mark for mark in marks if mark != second])
                self.assertTrue(any(f"2 keys of the legend are in {first}" in problem
                                    for problem in report.problems),
                                f"{name}: with the series in {second} repainted in {first}, two "
                                "series in one colour are not reported. Reported: "
                                f"{report.problems}")
                checked += 1
        self.assertGreater(checked, 0, "no committed figure has two colours of marks: nothing "
                                       "was checked")

    def changed_pages(self, change):
        """(problems, pages) of this repository with the <picture> elements of its pages changed.

        change(the text of a <picture> element, the page) returns the element
        as it is to be judged, and it has to change it. The pages are those
        with a <picture>, in a copy of them and of the figures.
        """
        directory = tempfile.mkdtemp(prefix="figures-test-")
        self.addCleanup(shutil.rmtree, directory, True)
        shutil.copytree(os.path.join(ROOT, *FIGURES.split("/")),
                        os.path.join(directory, *FIGURES.split("/")))
        checked = 0
        for page in markdown_files(ROOT):
            with open(os.path.join(ROOT, *page.split("/")), encoding="utf-8") as file:
                text = file.read()
            if "<picture" not in rendered(text):
                continue

            def changed(block):
                new = change(block.group(0), page)
                self.assertNotEqual(new, block.group(0), f"{page}: the <picture> is unchanged")
                return new

            text = re.sub(r"<picture\b[^>]*>.*?</picture\s*>", changed, text, flags=re.S | re.I)
            os.makedirs(os.path.dirname(os.path.join(directory, *page.split("/"))), exist_ok=True)
            with open(os.path.join(directory, *page.split("/")), "w", encoding="utf-8") as file:
                file.write(text)
            checked += 1
        self.assertGreater(checked, 0, "no page with a <picture>: nothing was checked")
        return markdown_problems(directory)[0], checked

    def test_the_pages_without_their_figures_for_narrow_screens_fail(self):
        """Refuse each page of this repository when it shows its wide figure at every width."""
        # Without the conditions on the width the first source of each scheme is shown
        # everywhere: the one for wide screens.
        problems, checked = self.changed_pages(
            lambda picture, page: re.sub(r"\s+and\s+\(min-width:[^)]*\)", "", picture))
        small = [problem for problem in problems if f"text needs {MIN_TEXT:g} px" in problem]
        self.assertEqual(len(small), 2 * checked, problems)     # the dark and the light file

    def test_the_pages_with_a_figure_shown_wider_than_it_is_fail(self):
        """Refuse each page of this repository when it stretches its figure for narrow screens."""
        def width_of_the_image(picture, page):
            image = re.search(r'<img\b[^>]*?\swidth="([^"]*)"', picture, re.I)
            self.assertIsNotNone(image, f"{page}: its <img> has no width")
            return image.group(1)

        # Every source as wide as the <img> says, which is the width of the wide figure: the
        # dark and the light file for narrow screens are stretched.
        problems, checked = self.changed_pages(lambda picture, page: re.sub(
            r'(<source\b[^>]*?\swidth=")[^"]*"', rf'\g<1>{width_of_the_image(picture, page)}"',
            picture, flags=re.I))
        stretched = [problem for problem in problems
                     if "its <source> says" in problem and "the page stretches it" in problem]
        self.assertEqual(len(stretched), 2 * checked, problems)
        self.assertEqual(len(problems), len(stretched), problems)
        # The <img> shows the file of the last source, the one for narrow screens: a viewer
        # that ignores the sources stretches it to the width of the <img>.
        problems, checked = self.changed_pages(lambda picture, page: re.sub(
            r'(<img\b[^>]*?\ssrc=")[^"]*"',
            lambda image: image.group(1) + re.findall(r'<source\b[^>]*?\ssrcset="([^"]*)"',
                                                      picture, re.I)[-1] + '"',
            picture, flags=re.I))
        self.assertEqual(len(problems), checked, problems)
        for problem in problems:
            self.assertIn("a viewer that ignores the sources stretches the figure", problem)


def repainted(text, colour):
    """An SVG file with its surface, the first element drawn, filled with another colour."""
    root = ElementTree.fromstring(text)
    surface = first_drawn(root)
    if "style" in surface.attrib:
        surface.set("style", ";".join(
            declaration for declaration in surface.get("style").split(";")
            if declaration.partition(":")[0].strip() != "fill"))
    surface.set("fill", colour)
    return ElementTree.tostring(root, encoding="unicode")


# --- The rules can fail: made-up figures and pages

GOOD = """<svg xmlns="http://www.w3.org/2000/svg" viewBox="-16 -16 232 132" width="232" height="132" font-family="Helvetica,Arial,sans-serif" font-size="12">
<title>A made-up figure</title>
<rect x="-15.5" y="-15.5" width="231" height="131" rx="6" fill="#ffffff" stroke="#d1d9e0"/>
<text x="0" y="14" font-weight="600" fill="#191919">Title</text>
<g id="legend">
<rect x="100" y="4" width="11" height="11" rx="2" fill="#1873d6"/>
<text x="117" y="14" fill="#666666">one</text>
<rect x="150" y="4" width="11" height="11" rx="2" fill="#d62a00"/>
<text x="167" y="14" fill="#666666">two</text>
</g>
<path d="M180 30V62" stroke="#e7e7e7"/>
<path d="M20 34h56a4 4 0 0 1 4 4v2a4 4 0 0 1 -4 4h-56z" fill="#1873d6"/>
<text x="85" y="43" font-size="10"><tspan font-weight="600" fill="#191919">3.0x</tspan><tspan dx="4" fill="#666666">12 to 4</tspan></text>
<path d="M20 48h26a4 4 0 0 1 4 4v2a4 4 0 0 1 -4 4h-26z" fill="#d62a00"/>
<text x="55" y="57" font-size="10"><tspan font-weight="600" fill="#191919">1.5x</tspan><tspan dx="4" fill="#666666">12 to 8</tspan></text>
<path d="M20 30V62" stroke="#c2c2c2"/>
<path d="M20 62v4" stroke="#c2c2c2"/>
<text x="20" y="78" font-size="10" text-anchor="middle" fill="#666666">1x</text>
</svg>
"""
SURFACE = '<rect x="-15.5" y="-15.5" width="231" height="131" rx="6" fill="#ffffff" stroke="#d1d9e0"/>'
GRID = '<path d="M180 30V62" stroke="#e7e7e7"/>'
# The same figure with a third series: its key at the front of the legend, its bar above the
# others.
THREE = GOOD.replace('<g id="legend">\n', '<g id="legend">\n'
                     '<rect x="50" y="4" width="11" height="11" rx="2" fill="#00a888"/>\n'
                     '<text x="67" y="14" fill="#666666">nil</text>\n').replace(
    '<path d="M20 34h56', '<path d="M20 20h30v6h-30z" fill="#00a888"/>\n<path d="M20 34h56')
# The same figure with text half as large: too small for a narrow screen, whatever it is called.
SMALL = GOOD.replace('font-size="10"', 'font-size="5"')
PICTURE = """<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/img/made-up-dark.svg">
  <source media="(prefers-color-scheme: light)" srcset="docs/img/made-up-light.svg">
  <img src="docs/img/made-up-light.svg" width="232" alt="A made-up figure.">
</picture>
"""
# A figure for wide screens and one for narrow ones: the wide ones first.
VARIANTS = """<picture>
  <source media="(prefers-color-scheme: dark) and (min-width: 900px)" srcset="docs/img/wide-dark.svg" width="232">
  <source media="(prefers-color-scheme: light) and (min-width: 900px)" srcset="docs/img/wide-light.svg" width="232">
  <source media="(prefers-color-scheme: dark)" srcset="docs/img/made-up-dark.svg" width="232">
  <source media="(prefers-color-scheme: light)" srcset="docs/img/made-up-light.svg" width="232">
  <img src="docs/img/wide-light.svg" width="232" alt="A made-up figure.">
</picture>
"""


def dark(figure):
    """A made-up figure in the colours of a dark variant."""
    figure = figure.replace('fill="#ffffff" stroke="#d1d9e0"', 'fill="#0d1117" stroke="#3d444d"')
    return (figure.replace("#191919", "#efefef").replace("#666666", "#9c9c9c")
            .replace("#1873d6", "#2582e3").replace("#d62a00", "#e33301"))


class Contrast(unittest.TestCase):
    """The contrast ratio is the one of WCAG 2."""

    def test_known_ratios(self):
        self.assertAlmostEqual(contrast("#000000", "#ffffff"), 21.0, places=9)
        self.assertAlmostEqual(contrast("#ffffff", "#000000"), 21.0, places=9)
        self.assertAlmostEqual(contrast("#336699", "#336699"), 1.0, places=9)
        # The two greys on either side of 4.5:1 against white.
        self.assertAlmostEqual(contrast("#767676", "#ffffff"), 4.54, places=2)
        self.assertAlmostEqual(contrast("#777777", "#ffffff"), 4.48, places=2)
        self.assertAlmostEqual(luminance("#ff0000"), 0.2126, places=9)

    def test_a_value_below_its_limit_is_written_below_it(self):
        """Write a value that is short of its limit with the decimals that show it."""
        self.assertEqual(short_of(5.0, 8), "5.0")
        self.assertEqual(short_of(3.168, 8), "3.2")
        self.assertEqual(short_of(7.94, 8), "7.9")
        # Rounded to one decimal these are the limit itself.
        self.assertEqual(short_of(7.97, 8), "7.97")
        self.assertEqual(short_of(7.996, 8), "7.996")
        self.assertEqual(short_of(14.955, 15), "14.96")
        self.assertEqual(short_of(4.48, 4.5, 2), "4.48")
        self.assertEqual(short_of(4.4956, 4.5, 2), "4.496")
        # A value that is not below the limit keeps its decimals.
        self.assertEqual(short_of(8.0, 8), "8.0")


class Separation(unittest.TestCase):
    """How far apart two colours are, for normal vision and with a colour-vision deficiency."""

    def test_known_separations(self):
        """Reproduce what the palette validator the colours were chosen with prints.

        Each line is a worst pair of one of its reports (100 times the
        distance in OKLab, one decimal): of the five series colours on all
        pairs, light and dark, and of the colours they replace.
        """
        for first, second, deficiency, printed in (
                ("#c48601", "#d62a00", "deuteranopia", 9.2),
                ("#bc3995", "#d62a00", None, 17.3),
                ("#d62a00", "#1873d6", "protanopia", 28.3),
                ("#d62a00", "#1873d6", None, 35.7),
                ("#d28e05", "#e33301", "deuteranopia", 9.4),
                ("#ca459d", "#e33301", None, 17.3),
                ("#e24d8b", "#00a888", "deuteranopia", 0.4),
                ("#c48601", "#e76624", None, 9.5),
                ("#d28e05", "#e76624", None, 9.8)):
            self.assertEqual(round(separation(first, second, deficiency), 1), printed,
                             (first, second, deficiency))
            self.assertAlmostEqual(separation(second, first, deficiency),
                                   separation(first, second, deficiency), places=9)
        # The tritanopia column of the same reports.
        self.assertEqual(round(separation("#d62a00", "#bc3995", "tritanopia"), 1), 9.2)
        self.assertEqual(round(separation("#e24d8b", "#e76624", "tritanopia"), 1), 3.4)
        self.assertEqual(separation("#336699", "#336699"), 0.0)
        # White and black: the whole of the lightness axis.
        self.assertAlmostEqual(separation("#ffffff", "#000000"), 100.0, places=3)

    def test_who_cannot_tell_two_colours_apart(self):
        self.assertEqual(alike("#1873d6", "#d62a00"), [])
        self.assertEqual([who for who, _, _ in alike("#066448", "#f2064c")],
                         ["a reader with protanopia"])
        self.assertEqual([who for who, _, _ in alike("#08a53a", "#f2064c")],
                         ["a reader with deuteranopia"])
        self.assertEqual([who for who, _, _ in alike("#338ced", "#00a888")],
                         ["a reader with tritanopia"])
        self.assertEqual([who for who, _, _ in alike("#23538e", "#4576b4")],
                         ["a reader with normal colour vision"])
        self.assertEqual(len(alike("#1873d6", "#1872d6")), 4)


class Boxes(unittest.TestCase):
    """Where a shape and a text are."""

    def test_the_box_of_a_path(self):
        # A bar of the charts: square at the axis, rounded at its end.
        self.assertEqual(path_box("M20 34h56a4 4 0 0 1 4 4v2a4 4 0 0 1 -4 4h-56z"),
                         (20.0, 34.0, 80.0, 44.0))
        self.assertEqual(path_box("M100 30V90"), (100.0, 30.0, 100.0, 90.0))
        self.assertEqual(path_box("M 10,10 l 5,5 L 0 20 H 30 v -25 z"), (0.0, -5.0, 30.0, 20.0))
        # Half a circle bulges past its end points, a quarter does not.
        for path, box in (("M0 0a10 10 0 1 1 20 0", (0, -10, 20, 0)),
                          ("M0 0a10 10 0 0 0 20 0", (0, 0, 20, 10)),
                          ("M0 0a10 10 0 0 1 10 10", (0, 0, 10, 10)),
                          ("M0 0A10 5 0 0 1 20 0", (0, -5, 20, 0))):
            for got, wanted in zip(path_box(path), box):
                self.assertAlmostEqual(got, wanted, places=9, msg=path)
        # A curve: the box around its control points.
        self.assertEqual(path_box("M10 10C20 20 40 20 50 10"), (10.0, 10.0, 50.0, 20.0))
        # Not followed: a rotated arc, a command with too few numbers, something else.
        for path in ("M0 0a10 5 30 0 0 20 0", "M0 0L10", "M0 0X5", "", "10 10"):
            self.assertIsNone(path_box(path), path)

    def test_the_box_of_a_shape_under_a_transform(self):
        self.assertEqual(shape_box("rect", {"x": "1", "y": "2", "width": "3", "height": "4"}),
                         (1.0, 2.0, 4.0, 6.0))
        self.assertEqual(shape_box("circle", {"cx": "5", "cy": "5", "r": "2"}),
                         (3.0, 3.0, 7.0, 7.0))
        self.assertEqual(shape_box("polygon", {"points": "0,0 4,0 2,3"}), (0.0, 0.0, 4.0, 3.0))
        self.assertIsNone(shape_box("rect", {"x": "1", "width": "50%", "height": "4"}))
        # A bar to the left, as the comparator chart writes it: mirrored at the axis.
        mirrored = transform_of("translate(272 0) scale(-1 1)")
        self.assertEqual(moved_box((0.0, 10.0, 40.0, 18.0), mirrored), (232.0, 10.0, 272.0, 18.0))
        self.assertEqual(transform_of("matrix(1 0 0 1 5 6)"), (1.0, 0.0, 0.0, 1.0, 5.0, 6.0))
        self.assertEqual(transform_of(""), IDENTITY)
        for transform in ("rotate(30)", "skewX(10)", "translate(1 2 3)", "scale(x)"):
            self.assertIsNone(transform_of(transform), transform)

    def test_boxes_that_touch_do_not_overlap(self):
        self.assertIsNone(overlap((0, 0, 10, 10), (10, 0, 20, 10)))
        self.assertIsNone(overlap((0, 0, 10, 10), (0, 10, 10, 20)))
        self.assertEqual(overlap((0, 0, 10, 10), (8, 9, 20, 20)), (2, 1))

    def test_the_width_of_a_text_is_that_of_the_widest_font(self):
        """Pin the box of a text to what Verdana and DejaVu Sans make of it."""
        # Ten digits in Verdana and in DejaVu Sans: 0.636 of the font size each (rounded up).
        self.assertAlmostEqual(figure_text.text_width("0123456789", 10), 63.7, places=9)
        # In the bold face of Verdana: 0.711.
        self.assertAlmostEqual(figure_text.text_width("0123456789", 10, "bold"), 71.1, places=9)
        self.assertAlmostEqual(figure_text.text_width("orient2d", 13, "mono"), 8 * 13 * 0.619,
                               places=9)
        # The line: as far above the baseline as in Segoe UI, as far below it as in Noto Sans.
        self.assertEqual(figure_text.line_box(10), (10.8, 2.93))
        with self.assertRaises(KeyError):
            figure_text.text_width("café", 10)
        sans = "-apple-system,'Segoe UI',Helvetica,Arial,sans-serif"
        self.assertEqual(figure_text.table_of(sans, "400"), "regular")
        self.assertEqual(figure_text.table_of(sans, "normal"), "regular")
        self.assertEqual(figure_text.table_of(sans, "600"), "bold")
        self.assertEqual(figure_text.table_of(sans, "bold"), "bold")
        self.assertEqual(figure_text.table_of("Menlo, monospace", "600"), "mono")
        for family in ("Georgia, serif", "Verdana", ""):
            self.assertIsNone(figure_text.table_of(family, "400"), family)
        self.assertIsNone(figure_text.table_of(sans, "bolder"))

    def test_a_text_is_broken_where_a_part_ends(self):
        parts = ["One two three.", "Four five.", ["Six seven;", "eight nine."]]
        wide = figure_text.text_width
        self.assertEqual(figure_text.wrapped(parts, 10, 1000),
                         ["One two three. Four five. Six seven; eight nine."])
        room = wide("One two three. Four five.", 10)
        self.assertEqual(figure_text.wrapped(parts, 10, room),
                         ["One two three. Four five.", "Six seven; eight nine."])
        self.assertEqual(figure_text.wrapped(parts, 10, wide("One two three.", 10)),
                         ["One two three.", "Four five.", "Six seven;", "eight nine."])
        # A part that is too long is broken at its spaces and starts a line.
        self.assertEqual(figure_text.wrapped(["A.", "One two three.", "Four."], 10,
                                             wide("One two", 10)),
                         ["A.", "One two", "three.", "Four."])
        for lines in (figure_text.wrapped(parts, 10, 80), figure_text.wrapped(parts, 10, 5)):
            self.assertEqual(" ".join(lines), "One two three. Four five. Six seven; eight nine.")


class BrokenFigures(unittest.TestCase):
    """A made-up figure passes, and each way of breaking it is reported."""

    def problems(self, old=None, new=None):
        self.assertTrue(old is None or old in GOOD, old)
        return svg_problems(GOOD if old is None else GOOD.replace(old, new), "made-up.svg")

    def refused(self, old, new, *words):
        problems = self.problems(old, new)
        self.assertEqual(len(problems), 1, problems)
        for word in words:
            self.assertIn(word, problems[0])

    def test_the_made_up_figure_passes(self):
        self.assertEqual(self.problems(), [])
        self.assertEqual(svg_problems(dark(GOOD), "made-up.svg"), [])
        self.assertEqual(svg_problems(SMALL, "made-up.svg"), [])
        # All of it was measured: "Title", "one", "two", "3.0x", "12 to 4", "1.5x", "12 to 8"
        # and "1x"; the surface, two swatches, two bars and three rules.
        report = svg_report(GOOD, "made-up.svg")
        self.assertEqual(drawn(ElementTree.fromstring(GOOD)), (31, 8))
        self.assertEqual((report.characters, report.shapes), (31, 8))
        self.assertEqual((report.surface, report.text, report.marks),
                         ("#ffffff", {"#191919", "#666666"}, {"#1873d6", "#d62a00"}))
        self.assertEqual((len(report.texts), len(report.mark_boxes), len(report.rules)), (6, 4, 3))
        self.assertEqual((report.smallest, report.view, report.width),
                         (10.0, (-16.0, -16.0, 232.0, 132.0), 232.0))
        # The label of the first bar: 3.0x in bold, four units, 12 to 4.
        box, shown = report.texts[3]
        self.assertEqual(shown, '"3.0x12 to 4"')
        wide = (figure_text.text_width("3.0x", 10, "bold") + 4
                + figure_text.text_width("12 to 4", 10))
        above, under = figure_text.line_box(10)
        for got, wanted in zip(box, (85, 43 - above, 85 + wide, 43 + under)):
            self.assertAlmostEqual(got, wanted, places=9)
        # The tick label is centred on its tick.
        box = report.texts[5][0]
        self.assertAlmostEqual((box[0] + box[2]) / 2, 20, places=9)

    def test_no_background(self):
        self.refused(SURFACE + "\n", "", "no surface")

    def test_the_background_is_not_the_first_element_drawn(self):
        text = GOOD.replace(SURFACE + "\n", "").replace("</svg>", SURFACE + "\n</svg>")
        problems = svg_problems(text, "made-up.svg")
        self.assertTrue(any("no surface" in problem for problem in problems), problems)

    def test_a_background_that_does_not_cover_the_viewbox(self):
        self.refused('x="-15.5" y="-15.5" width="231"', 'x="0" y="-15.5" width="215"',
                     "does not cover the viewBox")
        self.refused('height="131" rx="6"', 'height="100" rx="6"', "does not cover the viewBox")
        # Without its border the same rectangle is half a unit short on every side.
        self.refused(' stroke="#d1d9e0"', "", "does not cover the viewBox")

    def test_a_background_without_a_colour_of_its_own(self):
        self.refused('fill="#ffffff" stroke="#d1d9e0"', 'fill="none" stroke="#d1d9e0"', "no fill")
        self.refused('fill="#ffffff" stroke="#d1d9e0"',
                     'fill="#ffffff" fill-opacity="0.5" stroke="#d1d9e0"', "shows through")
        self.refused('fill="#ffffff" stroke="#d1d9e0"', 'fill="currentColor" stroke="#d1d9e0"',
                     "currentColor")
        self.refused('fill="#ffffff" stroke="#d1d9e0"', 'fill="white" stroke="#d1d9e0"', "#rrggbb")

    def test_corners_rounded_too_far_or_a_wide_border(self):
        self.refused('rx="6"', 'rx="40"', "rounded by 40")
        self.refused('x="-15.5" y="-15.5" width="231" height="131" rx="6" fill="#ffffff" '
                     'stroke="#d1d9e0"',
                     'x="4" y="4" width="192" height="92" rx="6" fill="#ffffff" '
                     'stroke="#d1d9e0" stroke-width="40"', "the border of the surface is 40 wide")

    def test_a_second_rectangle_over_the_surface(self):
        """Refuse a filled rectangle that covers the whole viewBox on top of the surface."""
        cover = '<rect x="-16" y="-16" width="232" height="132" fill="#1873d6"/>'
        # The blue of the first series has 3:1 against the white surface: as a mark it
        # passes, and the text that is then on blue is measured against white. It is also a
        # mark that every text lies on.
        for second in (cover, "<g>" + cover + "</g>"):
            problems = self.problems(SURFACE + "\n", SURFACE + "\n" + second + "\n")
            self.assertEqual(len(problems), 2, problems)
            self.assertIn("a second <rect> (fill #1873d6) covers the whole viewBox", problems[0])
            self.assertIn("6 times a text lies on a mark", problems[1])
        # A frame and a rectangle over a part of the figure hide nothing.
        self.assertEqual(self.problems(SURFACE + "\n", SURFACE + "\n" + cover.replace(
            'fill="#1873d6"', 'fill="none" stroke="#1873d6"') + "\n"), [])
        self.assertEqual(self.problems(SURFACE + "\n", SURFACE + "\n" + cover.replace(
            'x="-16" y="-16" width="232" height="132"', 'x="100" y="80" width="116" height="36"')
            + "\n"), [])
        # Not followed as a second surface: a rectangle that a transform moves there. As a
        # mark under the texts it is.
        problems = self.problems(SURFACE + "\n", SURFACE + "\n" + cover.replace(
            'x="-16"', 'x="-516" transform="translate(500 0)"') + "\n")
        self.assertEqual(len(problems), 1, problems)
        self.assertIn("6 times a text lies on a mark", problems[0])

    def test_an_image_with_other_proportions_than_its_viewbox(self):
        """Refuse a width and a height that leave bands of the page beside the surface."""
        size = ' width="232" height="132" font-family'
        self.refused(size, ' width="232" height="200" font-family', "232 by 200", "232 by 132",
                     "the proportions differ")
        self.refused(size, ' width="100%" height="132" font-family',
                     "the width of the image is '100%'")
        self.refused(size, ' width="232" height="0" font-family',
                     "the height of the image is '0'")
        self.refused(size, size.replace(" font-family", ' preserveAspectRatio="none" font-family'),
                     "preserveAspectRatio")
        self.refused('viewBox="-16 -16 232 132"', 'viewBox="-16 -16 232 0"', "has no area")
        # The same proportions at another size, in pixels, and one of the two alone, pass.
        for same in (' width="116" height="66" font-family',
                     ' width="464px" height="264px" font-family', ' width="464" font-family',
                     " font-family"):
            self.assertEqual(self.problems(size, same), [], same)

    def test_text_with_too_little_contrast(self):
        # 4.48:1 against white: just below.
        self.refused('fill="#666666">one', 'fill="#777777">one', '"one"', "4.48:1",
                     "text needs 4.5:1")
        self.refused('<tspan dx="4" fill="#666666">12 to 4', '<tspan dx="4" fill="#999999">12 to 4',
                     '"12 to 4"', "2.85:1")
        # The ink of the dark variant on the surface of the light one.
        self.refused('fill="#191919">Title', 'fill="#efefef">Title', '"Title"', "1.15:1")
        # A ratio that rounds to the one needed is written out: 4.4956.
        self.refused('fill="#666666">one', 'fill="#757779">one', "has 4.496:1 against",
                     "text needs 4.5:1")

    def test_text_without_a_fill_is_black(self):
        """Text with no fill anywhere is drawn black: legible on white, not on a dark surface."""
        self.assertEqual(self.problems(' fill="#666666">one', ">one"), [])
        problems = svg_problems(dark(GOOD).replace(' fill="#9c9c9c">one', ">one"), "made-up.svg")
        self.assertTrue(any('text in #000000 ("one")' in problem for problem in problems),
                        problems)

    def test_text_that_takes_its_colour_from_the_page(self):
        self.refused('fill="#666666">one', 'fill="currentColor">one', "currentColor")
        self.refused('fill="#666666">one', 'fill="#666666" fill-opacity="0.6">one',
                     "fill-opacity", "shows through")
        self.refused('fill="#666666">one', 'fill="#666666" opacity="0.6">one', "opacity")
        self.refused('fill="#666666">one', 'style="fill: #666666; opacity: 50%">one', "opacity")
        self.refused('fill="#666666">one', 'fill="rgba(0,0,0,0.6)">one', "#rrggbb")

    def test_a_mark_with_too_little_contrast(self):
        # A series, its key in the legend and its bar, in a yellow that has 2.05:1 against
        # white. The key and the bar of the other series are far from it for every reader.
        problems = self.problems("#d62a00", "#f2a600")
        self.assertEqual(len(problems), 2, problems)
        self.assertIn("a mark (<rect>, fill #f2a600) has 2.05:1 against the surface #ffffff: "
                      "marks need 3:1", problems[0])
        self.assertIn("a mark (<path>, fill #f2a600) has 2.05:1", problems[1])
        # A ratio that rounds to the one needed is written out: 2.9955.
        problems = self.problems("#d62a00", "#ed7206")
        self.assertEqual(len(problems), 2, problems)
        self.assertIn("a mark (<rect>, fill #ed7206) has 2.996:1 against", problems[0])
        # A mark is held to 3:1, not to the 4.5:1 of text: 3.02:1 passes.
        self.assertLess(contrast("#00a888", "#ffffff"), TEXT_RATIO)
        self.assertEqual(self.problems("#d62a00", "#c48601"), [])

    def test_two_series_that_a_reader_cannot_tell_apart(self):
        """Refuse two colours of marks that are alike for one kind of reader, any two of them."""
        def series(first, second):
            return svg_problems(GOOD.replace("#1873d6", first).replace("#d62a00", second),
                                "made-up.svg")

        for first, second, who, apart in (
                ("#066448", "#f2064c", "a reader with protanopia", "0.8"),
                ("#08a53a", "#f2064c", "a reader with deuteranopia", "0.3"),
                ("#338ced", "#00a888", "a reader with tritanopia", "3.9"),
                ("#23538e", "#4576b4", "a reader with normal colour vision", "11.9")):
            problems = series(first, second)
            self.assertEqual(len(problems), 1, problems)
            self.assertIn(f"the marks in {min(first, second)} and {max(first, second)} are "
                          f"{apart} apart for {who}", problems[0])
        # The orange and the yellow that the charts had: three readers at once.
        problems = series("#e76624", "#c48601")
        self.assertEqual(len(problems), 3, problems)
        self.assertIn("0.6 apart for a reader with deuteranopia", problems[1])
        self.assertIn("every two colours of marks need 8", problems[1])
        self.assertIn("9.5 apart for a reader with normal colour vision", problems[2])
        self.assertIn("every two colours of marks need 15", problems[2])
        # Every pair counts, not only neighbours: a third series, its key and its bar, between
        # two that are alike. The aqua is far from both; the magenta and it were alike in the
        # charts.
        self.assertEqual(svg_problems(THREE, "made-up.svg"), [])
        problems = svg_problems(THREE.replace("#d62a00", "#e24d8b"), "made-up.svg")
        self.assertEqual(len(problems), 1, problems)
        self.assertIn("the marks in #00a888 and #e24d8b are 0.4 apart for a reader with "
                      "deuteranopia", problems[0])
        # The colour of a rule and the inks of text are not colours of marks.
        self.assertLess(separation("#c2c2c2", "#e7e7e7"), NORMAL_SEPARATION)
        self.assertLess(separation("#191919", "#666666", "tritanopia"), 30)
        # A separation that rounds to the one needed is written out: 7.955 and 14.955.
        for second, who, apart, needed in (
                ("#06a56f", "a reader with tritanopia", "7.96", "8"),
                ("#2d39b1", "a reader with normal colour vision", "14.96", "15")):
            problems = series("#1873d6", second)
            self.assertEqual(len(problems), 1, problems)
            self.assertIn(f"are {apart} apart for {who} (100 times the distance in OKLab): "
                          f"every two colours of marks need {needed}", problems[0])

    def test_two_series_in_one_colour(self):
        """Refuse two series in the very same colour: one colour of marks, and no pair of them."""
        # Both series in the blue of the first: the two keys of the legend and the two bars.
        self.assertEqual(separation("#1873d6", "#1873d6"), 0.0)
        self.refused("#d62a00", "#1873d6", "2 keys of the legend are in #1873d6: series in one "
                     "colour cannot be told apart by any reader")
        self.assertEqual(svg_report(GOOD.replace("#d62a00", "#1873d6"), "made-up.svg").marks,
                         {"#1873d6"})
        # Two of three series in one colour, and not two that stand next to each other: the
        # first and the last key of the legend.
        self.assertEqual(svg_problems(THREE, "made-up.svg"), [])
        self.assertEqual(svg_report(THREE, "made-up.svg").keys,
                         [("#00a888",), ("#1873d6",), ("#d62a00",)])
        problems = svg_problems(THREE.replace("#00a888", "#d62a00"), "made-up.svg")
        self.assertEqual(len(problems), 1, problems)
        self.assertIn("2 keys of the legend are in #d62a00", problems[0])
        # The legend as it should be, and the bars of both series in the colour of the first;
        # the bar of the second in a colour that no key has.
        bar = 'v2a4 4 0 0 1 -4 4h-26z" fill="#d62a00"'
        self.refused(bar, bar.replace("#d62a00", "#1873d6"),
                     "the key in #d62a00 of the legend has no mark outside the legend")
        problems = self.problems(bar, bar.replace("#d62a00", "#00a888"))
        self.assertEqual(len(problems), 2, problems)
        self.assertIn("the marks in #00a888 have no key in the legend, whose keys are in "
                      "#1873d6, #d62a00", problems[0])
        self.assertIn("the key in #d62a00 of the legend has no mark outside", problems[1])
        # Without a legend the series are not known: marks in two colours need one.
        without = GOOD.replace('<g id="legend">\n', "").replace("</g>\n", "")
        self.assertNotIn("<g", without)
        problems = svg_problems(without, "made-up.svg")
        self.assertEqual(len(problems), 1, problems)
        self.assertIn("the marks have 2 colours (#1873d6, #d62a00) and the figure has no "
                      'legend: a <g id="legend"> with one key per series', problems[0])
        # One series needs none. (Two series in one colour without a legend pass as one.)
        self.assertEqual(svg_problems(without.replace("#d62a00", "#1873d6"), "made-up.svg"), [])
        # What is not followed: a second legend, and a key in two colours.
        self.refused("<text x=\"0\" y=\"14\"", '<g id="legend"></g><text x="0" y="14"',
                     '2 elements have the id "legend"')
        problems = self.problems('rx="2" fill="#d62a00"',
                                 'rx="2" fill="#d62a00" stroke="#00a888" stroke-width="2"')
        self.assertTrue(any("a key of the legend has the colours #d62a00 and #00a888" in problem
                            for problem in problems), problems)

    def test_grid_and_axis_lines_are_exempt_and_nothing_else_is(self):
        """A thin straight line is a rule; a thick, slanted or bent line is a mark."""
        self.assertLess(contrast("#e7e7e7", "#ffffff"), MARK_RATIO)
        for rule in ('<path d="M180 30H190" stroke="#e7e7e7"/>',
                     '<path d="M180 30L180 62" stroke="#e7e7e7"/>',
                     '<path d="M180,30 l0,32" stroke="#e7e7e7" stroke-width="0.5"/>',
                     '<line x1="180" y1="30" x2="180" y2="62" stroke="#e7e7e7"/>'):
            self.assertEqual(self.problems(GRID, rule), [], rule)
        for mark in ('<path d="M180 30V62" stroke="#e7e7e7" stroke-width="2"/>',
                     '<path d="M180 30L200 62" stroke="#e7e7e7"/>',
                     '<path d="M180 30V62H200" stroke="#e7e7e7" fill="none"/>',
                     '<line x1="180" y1="30" x2="200" y2="62" stroke="#e7e7e7"/>',
                     '<rect x="180" y="30" width="1" height="32" fill="#e7e7e7"/>'):
            problems = self.problems(GRID, mark)
            self.assertTrue(any("a mark" in problem and "1.24:1" in problem
                                for problem in problems), (mark, problems))
        # A rule still may not take its colour from the page. (A line without a colour of its
        # own is no rule: it is then judged as a mark, in the black of a fill that is not
        # set, and no key of the legend is black.)
        problems = self.problems(GRID, '<path d="M180 30V62" stroke="currentColor"/>')
        self.assertEqual(len(problems), 2, problems)
        self.assertIn("the stroke of a <path> is currentColor", problems[0])
        self.assertIn("the marks in #000000 have no key in the legend", problems[1])
        self.refused(GRID, '<path d="M180 30V62" fill="none" stroke="currentColor"/>',
                     "currentColor")
        self.refused(GRID, '<path d="M180 30V62" stroke="#e7e7e7" stroke-opacity="0.5"/>',
                     "shows through")

    def test_what_cannot_be_evaluated_fails(self):
        self.refused('<text x="0"', '<style>text { fill: #ffffff }</style><text x="0"', "<style>",
                     "not evaluated")
        self.refused('<rect x="150"', '<rect filter="url(#blur)" x="150"', "filter")
        # A series in a gradient: its key and its bar.
        problems = self.problems("#d62a00", "url(#gradient)")
        self.assertEqual(len(problems), 2, problems)
        self.assertIn("the fill of a <rect> is 'url(#gradient)': this test evaluates colours "
                      "written as #rrggbb", problems[0])
        self.assertIn("the fill of a <path> is 'url(#gradient)'", problems[1])
        # A style sheet outside the file, named by a processing instruction, which the
        # parser drops. The XML declaration is none.
        declaration = '<?xml version="1.0"?>\n'
        self.assertEqual(svg_problems(declaration + GOOD, "made-up.svg"), [])
        sheet = '<?xml-stylesheet type="text/css" href="style.css"?>\n'
        for text in (sheet + GOOD, declaration + sheet + GOOD):
            problems = svg_problems(text, "made-up.svg")
            self.assertEqual(len(problems), 1, problems)
            self.assertIn("the processing instruction <?xml-stylesheet", problems[0])
        without = GOOD.replace('viewBox="-16 -16 232 132" ', "")
        self.assertEqual(svg_problems(without, "made-up.svg"),
                         ["made-up.svg: no viewBox of four numbers"])
        self.assertEqual(len(svg_problems(GOOD.replace("</svg>", ""), "made-up.svg")), 1)

    def test_texts_that_overlap(self):
        """Refuse two texts whose boxes share an area in the widest font."""
        title = '<text x="0" y="14" font-weight="600" fill="#191919">Title</text>'
        self.refused(title, title + '\n<text x="10" y="18" fill="#191919">Sub</text>',
                     '1 pairs of texts overlap in a font as wide as Verdana: "Title" and "Sub"')
        # A line lower they only touch, and so do two labels one behind the other.
        line = sum(figure_text.line_box(12))
        self.assertEqual(self.problems(title, title + f'\n<text x="22" y="{14 + line}" '
                                       'fill="#191919">Sub</text>'), [])
        self.refused(title, title + f'\n<text x="22" y="{14 + line - 0.5}" fill="#191919">Sub'
                     "</text>", "1 pairs of texts overlap", " by 0.5 units)")
        behind = figure_text.text_width("Title", 12, "bold")
        self.assertEqual(self.problems(title, title + f'\n<text x="{behind}" y="14" '
                                       'fill="#191919">Sub</text>'), [])
        self.refused(title, title + f'\n<text x="{behind - 0.5}" y="14" fill="#191919">Sub</text>',
                     "1 pairs of texts overlap", "(by 0.5 by ")
        # A text that ends at its x, or is centred on it, is where its anchor puts it.
        self.assertEqual(self.problems(title, title + '\n<text x="95" y="14" text-anchor="end" '
                                       'fill="#191919">Sub</text>'), [])
        self.refused(title, title + '\n<text x="50" y="14" text-anchor="end" fill="#191919">'
                     "Sub</text>", "1 pairs of texts overlap")
        self.refused(title, title + '\n<text x="40" y="14" text-anchor="middle" fill="#191919">'
                     "Sub</text>", "1 pairs of texts overlap")

    def test_room_for_the_widest_font(self):
        """Refuse a figure that has room for its text in a narrow font alone."""
        # The image ends at 216. "two mo" ends at 205.7 in Arial, more than 8 units before it,
        # and at 212.3 in the widest font.
        self.refused(">two<", ">two mo<",
                     'the text "two mo" ends 3.7 units inside the edge of the image in a font as '
                     "wide as Verdana: text needs 8 units to the edge")
        self.refused(">two<", ">two series<", '"two series" ends 13.0 units outside the edge')
        # "one more" runs into the swatch of the second series and into its name.
        problems = svg_problems(GOOD.replace(">one<", ">one more<"), "made-up.svg")
        self.assertEqual(len(problems), 2, problems)
        self.assertIn('1 pairs of texts overlap in a font as wide as Verdana: "one more" and '
                      '"two"', problems[0])
        self.assertIn('1 times a text lies on a mark in a font as wide as Verdana: "one more" on '
                      "a mark (<rect>, fill #d62a00", problems[1])
        # Bold text is wider than the same text in the regular face.
        self.assertEqual(self.problems(">two<", ">two m<"), [])
        self.refused(' fill="#666666">two<', ' font-weight="700" fill="#666666">two m<',
                     '"two m" ends 6.3 units inside the edge')
        # Near the edge: a text that starts 4 units inside the image, and one 4 outside it.
        title = '<text x="0" y="14" font-weight="600"'
        self.refused(title, title.replace('x="0"', 'x="-12"'),
                     'the text "Title" ends 4.0 units inside the edge of the image')
        self.refused(title, title.replace('x="0"', 'x="-20"'),
                     'the text "Title" ends 4.0 units outside the edge of the image')
        # A distance that rounds to the one needed is written out.
        self.refused(title, title.replace('x="0"', 'x="-8.03"'),
                     'the text "Title" ends 7.97 units inside the edge of the image')
        self.refused('y="78" font-size="10" text-anchor="middle"',
                     'y="107" font-size="10" text-anchor="middle"', '"1x" ends 6.1 units inside')

    def test_a_text_on_a_mark(self):
        """Refuse a text whose box shares an area with a bar or a swatch."""
        self.refused('<text x="85" y="43"', '<text x="30" y="43"',
                     '1 times a text lies on a mark in a font as wide as Verdana: "3.0x12 to 4" '
                     "on a mark (<path>, fill #1873d6; by 50.0 by 10.0 units)")
        # The label directly behind its bar touches it.
        self.assertEqual(self.problems('<text x="85" y="43"', '<text x="80" y="43"'), [])
        # A bar to the left of the axis, mirrored: its label may not stand on it either.
        # It is drawn from 0 to 14 and stands between 86 and 100.
        left = ('<path d="M0 34h10a4 4 0 0 1 4 4v2a4 4 0 0 1 -4 4h-10z" '
                'transform="translate(100 0) scale(-1 1)" fill="#1873d6"/>')
        bar = '<path d="M20 34h56a4 4 0 0 1 4 4v2a4 4 0 0 1 -4 4h-56z" fill="#1873d6"/>'
        label = '<text x="85" y="43" font-size="10">'
        mirrored = GOOD.replace(bar, left)
        self.assertEqual(svg_problems(mirrored.replace(
            label, '<text x="105" y="43" font-size="10">'), "made-up.svg"), [])
        self.assertEqual(svg_problems(mirrored.replace(
            label, '<text x="86" y="43" text-anchor="end" font-size="10">'), "made-up.svg"), [])
        problems = svg_problems(mirrored.replace(
            label, '<text x="90" y="43" text-anchor="end" font-size="10">'), "made-up.svg")
        self.assertEqual(len(problems), 1, problems)
        self.assertIn("on a mark (<path>, fill #1873d6; by 4.0 by 10.0 units)", problems[0])
        # A shape without a fill is where its outline is: a frame around a text is no mark
        # under it, and the line of a line chart is none either.
        frame = '<rect x="-4" y="0" width="40" height="20" fill="none" stroke="#1873d6"/>'
        line = '<path d="M0 26L60 20L120 26" fill="none" stroke="#1873d6" stroke-width="2"/>'
        for shape in (frame, line, '<polyline points="0,26 60,20 120,26" fill="none" '
                      'stroke="#1873d6" stroke-width="2"/>'):
            self.assertEqual(self.problems(SURFACE + "\n", SURFACE + "\n" + shape + "\n"), [],
                             shape)
        self.refused(SURFACE + "\n", SURFACE + "\n" + frame.replace('x="-4"', 'x="10"') + "\n",
                     '1 times a text lies on a mark', '"Title" on a mark (<rect>, stroke #1873d6')
        self.refused(SURFACE + "\n", SURFACE + "\n" + line.replace("M0 26L60 20", "M0 26L60 10")
                     + "\n", '"Title" on a mark (<path>, stroke #1873d6')

    def test_a_rule_through_a_text(self):
        """Refuse a grid line, an axis line or a tick that passes through a text."""
        self.refused(GRID, '<path d="M130 30V62" stroke="#e7e7e7"/>',
                     '1 times a rule passes through a text in a font as wide as Verdana: '
                     '"3.0x12 to 4" and the rule in #e7e7e7 from (130, 30) to (130, 62)')
        # Half a unit of the rule's stroke lies on either side of its line.
        ends = 85 + figure_text.text_width("3.0x", 10, "bold") + 4 + figure_text.text_width(
            "12 to 4", 10)
        self.assertEqual(self.problems(GRID, f'<path d="M{ends + 0.5} 30V62" stroke="#e7e7e7"/>'),
                         [])
        self.refused(GRID, f'<path d="M{ends + 0.4} 30V62" stroke="#e7e7e7"/>', "1 times a rule")
        # Through both labels, and a tick that reaches into its label.
        self.refused(GRID, '<path d="M100 30V62" stroke="#e7e7e7"/>', "2 times a rule passes")
        self.refused('<path d="M20 62v4"', '<path d="M20 62v8"', '"1x" and the rule in #c2c2c2')
        # In front of the labels and under them it passes through none.
        self.assertEqual(self.problems(GRID, '<path d="M152 30V62" stroke="#e7e7e7"/>'), [])
        self.assertEqual(self.problems(GRID, '<path d="M20 64H200" stroke="#e7e7e7"/>'), [])

    def test_where_a_text_or_a_mark_is_cannot_be_told(self):
        """Refuse what moves or reshapes a text or a mark in a way that is not followed."""
        text = '<text x="167" y="14" fill="#666666">two</text>'
        for changed, words in (
                (text.replace(' fill=', ' transform="rotate(-90 167 14)" fill='),
                 "under a transform"),
                (text.replace(' fill=', ' textLength="30" fill='), "has textLength"),
                (text.replace(' fill=', ' letter-spacing="2" fill='), "has letter-spacing"),
                (text.replace(' fill=', ' dx="3" fill='), "has dx"),
                (text.replace(' fill=', ' font-size="1em" fill='), "has the font-size '1em'"),
                (text.replace(' fill=', ' font-family="Georgia, serif" fill='),
                 "has the font-family 'Georgia, serif'"),
                (text.replace(' fill=', ' font-weight="bolder" fill='),
                 "has the font-weight 'bolder'"),
                (text.replace(' fill=', ' text-anchor="right" fill='), "has the text-anchor"),
                (text.replace('x="167"', 'x="10 20"'), "no x and y that are plain numbers"),
                (text.replace(">two<", ">twö<"), "has the character"),
                (text.replace(">two<", "><tspan>t<tspan>w</tspan></tspan>o<"),
                 "more in it than plain <tspan> elements"),
                (text.replace(">two<", '>t<tspan dy="3">w</tspan>o<'), "has a <tspan> with dy"),
                (text.replace(">two<", '>t<tspan font-style="italic">w</tspan>o<'),
                 "has font-style 'italic'"),
                (text.replace(">two<", '>t<tspan x="180">w</tspan>o<'), "has a <tspan> with x")):
            problems = self.problems(text, changed)
            self.assertEqual(len(problems), 1, (changed, problems))
            self.assertIn(words, problems[0])
            self.assertIn("this test cannot tell where the text is", problems[0])
        # A <g> hands its transform down.
        problems = self.problems(text, f'<g transform="translate(0 2)">{text}</g>')
        self.assertEqual(len(problems), 1, problems)
        self.assertIn('the text "two" is under a transform', problems[0])
        # A property that the <svg> hands down to every text, unless it has the value that
        # changes nothing.
        root = ' font-size="12">'
        problems = svg_problems(GOOD.replace(root, ' font-size="12" letter-spacing="1">'),
                                "made-up.svg")
        self.assertEqual(len(problems), 1, problems)
        self.assertIn("the text \"Title\" (and 5 more) has letter-spacing '1'", problems[0])
        self.assertEqual(svg_problems(GOOD.replace(
            root, ' font-size="12" letter-spacing="normal" font-style="normal">'),
            "made-up.svg"), [])
        # Without a font-family a browser takes its own font.
        problems = svg_problems(GOOD.replace(' font-family="Helvetica,Arial,sans-serif"', ""),
                                "made-up.svg")
        self.assertEqual(len(problems), 1, problems)
        self.assertIn("the text \"Title\" (and 5 more) has the font-family ''", problems[0])
        # Marks and rules.
        bar = '<path d="M20 48h26a4 4 0 0 1 4 4v2a4 4 0 0 1 -4 4h-26z" fill="#d62a00"/>'
        for changed in (bar.replace(' fill=', ' transform="rotate(10)" fill='),
                        bar.replace("a4 4 0 0 1 4 4", "a4 4 45 0 1 4 4"),
                        bar.replace("a4 4 0 0 1 4 4v2", "a4 4 0 0 1 4v2")):
            self.refused(bar, changed, "a mark (<path>, fill #d62a00) has a shape or a transform "
                         "that this test does not follow")
        self.refused(GRID, GRID.replace(" stroke=", ' transform="skewX(20)" stroke='),
                     "a rule (<path>, stroke #e7e7e7) is under a transform")


class BrokenPages(unittest.TestCase):
    """A made-up page passes, and each way of showing a figure wrongly is reported."""

    FIGURES = {"made-up-light.svg": GOOD, "made-up-dark.svg": dark(GOOD)}
    BOTH = {**FIGURES, "wide-light.svg": SMALL, "wide-dark.svg": dark(SMALL)}

    def tree(self, directory, page, figures=None):
        os.makedirs(os.path.join(directory, "docs", "img"))
        for name, text in (self.FIGURES if figures is None else figures).items():
            with open(os.path.join(directory, "docs", "img", name), "w", encoding="utf-8") as file:
                file.write(text)
        with open(os.path.join(directory, "README.md"), "w", encoding="utf-8") as file:
            file.write(page)

    def pages(self, page, **how):
        with tempfile.TemporaryDirectory() as directory:
            self.tree(directory, page, **how)
            figures, _ = figure_problems(directory)
            self.assertEqual(figures, [])
            return markdown_problems(directory)[0]

    def refused(self, page, *words, **how):
        problems = self.pages(page, **how)
        self.assertEqual(len(problems), 1, problems)
        for word in words:
            self.assertIn(word, problems[0])

    def test_the_made_up_page_passes(self):
        self.assertEqual(self.pages("# A page\n\n" + PICTURE + "\nText.\n"), [])

    def test_one_variant_alone(self):
        self.refused("# A page\n\n![A made-up figure.](docs/img/made-up-light.svg)\n",
                     "README.md:3", "one variant of a figure, alone")
        self.refused('<img src="docs/img/made-up-dark.svg" alt="A made-up figure.">\n',
                     "README.md:1", "one variant of a figure, alone")
        self.refused("![A made-up figure.][figure]\n\n[figure]: docs/img/made-up-light.svg\n",
                     "README.md:1", "one variant of a figure, alone")
        self.refused(PICTURE + "\n![The same again.](docs/img/made-up-dark.svg)\n",
                     "README.md:7", "one variant of a figure, alone")
        self.refused("![A figure.](https://example.org/figures/made-up-dark.svg?raw=true)\n",
                     "one variant of a figure, alone")

    def test_a_picture_without_both_sources(self):
        lines = PICTURE.splitlines(keepends=True)
        self.assertIn("dark", lines[1])
        self.assertIn("light", lines[2])
        self.refused("".join(lines[:2] + lines[3:]), "README.md:1",
                     "no <source> for (prefers-color-scheme: light)")
        self.refused("".join(lines[:1] + lines[2:]),
                     "no <source> for (prefers-color-scheme: dark)")
        self.refused(PICTURE.replace("made-up-dark.svg", "made-up-light.svg"),
                     "the source for the dark scheme", "not one file NAME-dark.svg")

    def test_a_picture_that_shows_something_else(self):
        self.refused(PICTURE.replace('<img src="docs/img/made-up-light.svg"',
                                     '<img src="docs/img/other.svg"'),
                     "not one of its sources")
        self.refused(PICTURE.replace(' alt="A made-up figure."', ""), "no alt text")
        self.refused(PICTURE.replace(' alt="A made-up figure."', ' alt=" "'), "no alt text")
        problems = self.pages(PICTURE.replace('srcset="docs/img/made-up-dark.svg"',
                                              'srcset="docs/made-up-dark.svg"'))
        self.assertEqual(len(problems), 2, problems)
        self.assertIn("'docs/made-up-dark.svg' is not a file under docs/img", problems[0])
        self.assertIn("not the two variants of one figure", problems[1])

    def test_text_too_small_on_a_narrow_screen(self):
        """Refuse a page that shows a narrow screen a figure whose text is too small there."""
        # The made-up figure is 232 units wide, shown 232 px wide, and its smallest text is 10
        # units high: 10 px. With text of 5 units, or shown at half its width: 5 px.
        problems = self.pages(PICTURE, figures={"made-up-light.svg": SMALL,
                                                "made-up-dark.svg": dark(SMALL)})
        self.assertEqual(len(problems), 2, problems)
        self.assertIn("README.md:1: the <picture>: on a screen 360 px wide it shows "
                      "'docs/img/made-up-dark.svg' 232 px wide, and the smallest text of that "
                      "file is 5.0 px high there: text needs 8 px", problems[0])
        self.assertIn("'docs/img/made-up-light.svg' 232 px wide", problems[1])
        problems = self.pages(PICTURE.replace('width="232"', 'width="116"'))
        self.assertEqual(len(problems), 2, problems)
        self.assertIn("116 px wide, and the smallest text of that file is 5.0 px high",
                      problems[0])
        # A height that rounds to the one needed is written out.
        close = GOOD.replace('font-size="10"', 'font-size="7.97"')
        problems = self.pages(PICTURE, figures={"made-up-light.svg": close,
                                                "made-up-dark.svg": dark(close)})
        self.assertEqual(len(problems), 2, problems)
        self.assertIn("the smallest text of that file is 7.97 px high there: text needs 8 px",
                      problems[0])
        # A figure that is wider than the column of a narrow screen is shown as wide as the
        # column: 294 px, where the smallest text of a figure 872 wide needs 24 units.
        wide = GOOD.replace('viewBox="-16 -16 232 132" width="232" height="132"',
                            'viewBox="-16 -16 928 528" width="928" height="528"').replace(
            'width="231" height="131" rx="6"', 'width="927" height="527" rx="6"')
        figures = {"made-up-light.svg": wide, "made-up-dark.svg": dark(wide)}
        problems = self.pages(PICTURE.replace('width="232"', 'width="928"'), figures=figures)
        self.assertEqual(len(problems), 2, problems)
        self.assertIn("294 px wide, and the smallest text of that file is 3.2 px high",
                      problems[0])
        # Where the <img> names no width the figure has its own.
        self.assertEqual(len(self.pages(PICTURE.replace(' width="232"', ""), figures=figures)), 2)
        self.assertEqual(self.pages(PICTURE.replace(' width="232"', "")), [])
        problems = self.pages(PICTURE.replace('width="232"', 'width="50%"'))
        self.assertEqual(len(problems), 2, problems)
        self.assertIn("the width '50%' of 'docs/img/made-up-dark.svg': this test evaluates a "
                      "positive number of pixels", problems[0])

    def test_a_figure_for_narrow_screens(self):
        """Accept a figure for wide screens with small text where narrow screens get another."""
        self.assertEqual(self.pages(VARIANTS, figures=self.BOTH), [])
        # The same sources, the ones for narrow screens first: on a wide screen the figure for
        # narrow ones, and for a reader who has chosen a theme the first of that theme.
        lines = VARIANTS.splitlines(keepends=True)
        narrow_first = "".join(lines[:1] + [
            lines[3].replace("(prefers-color-scheme: dark)",
                             "(prefers-color-scheme: dark) and (max-width: 899px)"),
            lines[4].replace("(prefers-color-scheme: light)",
                             "(prefers-color-scheme: light) and (max-width: 899px)"),
            lines[1].replace(" and (min-width: 900px)", ""),
            lines[2].replace(" and (min-width: 900px)", "")] + lines[5:])
        problems = self.pages(narrow_first, figures=self.BOTH)
        self.assertEqual(len(problems), 2, problems)
        for problem, scheme in zip(problems, ("dark", "light")):
            self.assertIn(f"its first <source> for the {scheme} scheme "
                          f"('docs/img/made-up-{scheme}.svg') is not the one for a wide screen",
                          problem)
            self.assertIn("GitHub shows the first source of a theme at every width", problem)
        # The source for wide screens of one scheme without its condition: that scheme never
        # gets the figure for narrow screens.
        problems = self.pages(VARIANTS.replace(
            "(prefers-color-scheme: dark) and (min-width: 900px)", "(prefers-color-scheme: dark)"),
            figures=self.BOTH)
        self.assertEqual(len(problems), 2, problems)
        self.assertIn("not the two variants of one figure (on a screen 360 px wide: "
                      "docs/img/made-up and docs/img/wide)", problems[0])
        self.assertIn("'docs/img/wide-dark.svg' 232 px wide, and the smallest text of that file "
                      "is 5.0 px high", problems[1])
        # A screen that no source is for.
        self.refused(VARIANTS.replace('<source media="(prefers-color-scheme: dark)" ',
                                      '<source media="(prefers-color-scheme: dark) and '
                                      '(max-width: 300px)" '), figures=self.BOTH, *(
            "no <source> for (prefers-color-scheme: dark) on a screen 360 px wide",))
        # A width of its own for the source of narrow screens: half of the figure's.
        problems = self.pages(VARIANTS.replace('made-up-dark.svg" width="232"',
                                               'made-up-dark.svg" width="116"'), figures=self.BOTH)
        self.assertEqual(len(problems), 1, problems)
        self.assertIn("'docs/img/made-up-dark.svg' 116 px wide", problems[0])

    def test_a_figure_shown_wider_than_it_is(self):
        """Refuse a page that stretches a figure: by a source, by the <img>, for any viewer."""
        # A figure for wide screens that is 464 px wide, and the one for narrow screens, 232.
        wider = SMALL.replace('width="232" height="132"', 'width="464" height="264"')
        figures = {**self.FIGURES, "wide-light.svg": wider, "wide-dark.svg": dark(wider)}
        page = VARIANTS.replace('wide-dark.svg" width="232"', 'wide-dark.svg" width="464"')
        page = page.replace('wide-light.svg" width="232"', 'wide-light.svg" width="464"')
        page = page.replace('<img src="docs/img/wide-light.svg" width="232"',
                            '<img src="docs/img/wide-light.svg" width="464"')
        self.assertEqual(self.pages(page, figures=figures), [])
        # Without a width of its own a source is as wide as the <img> says: the figure for
        # narrow screens stretched to the 464 of the <img>.
        narrow = 'made-up-dark.svg" width="232"'
        problems = self.pages(page.replace(narrow, 'made-up-dark.svg"'), figures=figures)
        self.assertEqual(len(problems), 1, problems)
        self.assertIn("'docs/img/made-up-dark.svg' is 232 px wide and its <source> has no width: "
                      "the page stretches it to the 464 px of the <img>", problems[0])
        # With the width of the wide figure it is stretched as far, and a source for wide
        # screens that says more than its file has is stretched too.
        problems = self.pages(page.replace(narrow, 'made-up-dark.svg" width="464"'),
                              figures=figures)
        self.assertEqual(len(problems), 1, problems)
        self.assertIn("'docs/img/made-up-dark.svg' is 232 px wide and its <source> says 464: the "
                      "page stretches it to that", problems[0])
        self.refused(page.replace('srcset="docs/img/wide-light.svg" width="464"',
                                  'srcset="docs/img/wide-light.svg" width="928"'),
                     "'docs/img/wide-light.svg' is 464 px wide and its <source> says 928",
                     figures=figures)
        # A viewer that ignores the sources shows the <img>: the figure for narrow screens
        # there, as wide as the one for wide screens, is stretched. At its own width it is not.
        fallback = page.replace('<img src="docs/img/wide-light.svg" width="464"',
                                '<img src="docs/img/made-up-light.svg" width="464"')
        self.assertNotEqual(fallback, page)
        self.refused(fallback, "its <img> is 464 px wide and shows 'docs/img/made-up-light.svg', "
                     "which is 232 px wide: a viewer that ignores the sources stretches the "
                     "figure", figures=figures)
        self.assertEqual(self.pages(fallback.replace('made-up-light.svg" width="464" alt',
                                                     'made-up-light.svg" width="232" alt'),
                                    figures=figures), [])
        # A width that is no number of pixels: of the <img> where every source has its own,
        # and of a source for wide screens.
        self.refused(page.replace('<img src="docs/img/wide-light.svg" width="464"',
                                  '<img src="docs/img/wide-light.svg" width="50%"'),
                     "the width '50%' of its <img>: this test evaluates a positive number of "
                     "pixels", figures=figures)
        self.refused(page.replace('wide-dark.svg" width="464"', 'wide-dark.svg" width="auto"'),
                     "the width 'auto' of 'docs/img/wide-dark.svg': this test evaluates a "
                     "positive number of pixels", figures=figures)

    def test_a_media_condition_that_is_not_followed(self):
        for condition in ("(prefers-color-scheme: dark) and (orientation: portrait)",
                          "(prefers-color-scheme: dark), (max-width: 600px)",
                          "not all and (prefers-color-scheme: dark)",
                          "(prefers-color-scheme: dark) and (min-width: 40em)",
                          "(prefers-color-scheme: dark) and (min-width: 600px) and "
                          "(min-width: 700px)"):
            problems = self.pages(PICTURE.replace("(prefers-color-scheme: dark)", condition))
            self.assertTrue(problems and all("README.md:1" in problem for problem in problems),
                            problems)
            self.assertIn(f"has a <source> with the media condition {condition!r}", problems[0])
        self.assertEqual(media_of("(prefers-color-scheme: dark) and (min-width: 1100px)"),
                         {"scheme": "dark", "min-width": 1100.0})
        self.assertEqual(media_of(" ( Prefers-Color-Scheme : LIGHT ) AND (max-width:600px) "),
                         {"scheme": "light", "max-width": 600.0})
        asked = media_of("(prefers-color-scheme: dark) and (min-width: 1100px)")
        self.assertTrue(holds(asked, "dark", 1100) and holds(asked, "dark", WIDE_SCREEN))
        self.assertFalse(holds(asked, "dark", 1099) or holds(asked, "light", WIDE_SCREEN))

    def test_an_image_that_is_not_a_figure(self):
        self.refused("![A screenshot.](docs/screenshot.png)\n", "not a figure")
        # Images at other addresses are not checked.
        self.assertEqual(self.pages(PICTURE + "\n![A badge.](https://example.org/badge.svg)\n"), [])

    def test_code_and_comments_are_not_references(self):
        page = (PICTURE + "\nWrite `![alt](docs/img/made-up-light.svg)` and not\n\n```html\n"
                '<img src="docs/img/made-up-dark.svg">\n```\n\n'
                "<!-- ![old](docs/img/made-up-dark.svg) -->\n")
        self.assertEqual(self.pages(page), [])

    def test_an_indented_code_block_is_code_only_where_it_certainly_is_one(self):
        """Take an indented line for code after a blank line at the margin, and nowhere else."""
        alone = "    ![alone](docs/img/made-up-dark.svg)\n"
        for page in (PICTURE + "\nAn example:\n\n" + alone + "\nText.\n",
                     alone + "\n" + alone + "\n" + PICTURE,
                     PICTURE + "\nAn example:\n\n\t![alone](docs/img/made-up-dark.svg)\n",
                     PICTURE + "\n<!-- a comment -->\n" + alone,
                     # After a paragraph at the margin the list is over.
                     PICTURE + "\n- an item\n\nA paragraph.\n\n" + alone):
            self.assertEqual(self.pages(page), [], page)
        # A reference: the line continues a paragraph, ...
        self.refused(PICTURE + "\nA paragraph\n" + alone, "README.md:8",
                     "one variant of a figure, alone")
        # ... it is a paragraph of a list item or of a footnote, ...
        self.refused(PICTURE + "\n- an item\n\n" + alone, "README.md:9", "alone")
        self.refused(PICTURE + "\n1. an item\n   and more of it\n\n" + alone, "README.md:10",
                     "alone")
        self.refused(PICTURE + "\nText.[^1]\n\n[^1]: A note.\n\n" + alone, "README.md:11",
                     "alone")
        # ... or an <img> in an element that a blank line does not end.
        self.refused(PICTURE + '\n<pre>\n\n    <img src="docs/img/made-up-dark.svg" alt="alone">'
                     "\n</pre>\n", "README.md:9", "alone")

    def test_in_a_git_work_tree_the_pages_are_the_files_git_tracks(self):
        """Read the pages git tracks, and not other files that lie in the tree."""
        if shutil.which("git") is None:
            self.skipTest("git is not installed")
        directory = tempfile.mkdtemp(prefix="figures-test-")
        self.addCleanup(shutil.rmtree, directory, True)
        self.tree(directory, PICTURE)
        os.makedirs(os.path.join(directory, "vendor", "lib"))
        with open(os.path.join(directory, "vendor", "lib", "README.md"), "w",
                  encoding="utf-8") as file:
            file.write("# Somebody else's library\n\n![logo](logo.png)\n")

        def git(*arguments):
            done = subprocess.run(["git", "-C", directory, *arguments], stdout=subprocess.PIPE,
                                  stderr=subprocess.STDOUT, text=True, timeout=60)
            self.assertEqual(done.returncode, 0, done.stdout)

        # Not a git work tree: the tree is searched, and the page of the library is read.
        self.assertIsNone(tracked_files(directory))
        self.assertEqual(markdown_files(directory), ["README.md", "vendor/lib/README.md"])
        self.assertEqual(len(markdown_problems(directory)[0]), 1)
        # A git work tree that does not track the library: its page is not read.
        git("init", "-q")
        git("add", "README.md", "docs")
        self.assertEqual(markdown_files(directory), ["README.md"])
        self.assertEqual(markdown_problems(directory)[0], [])
        # Once git tracks the page it is read, and refused.
        git("add", "vendor")
        problems = markdown_problems(directory)[0]
        self.assertEqual(len(problems), 1, problems)
        self.assertIn("vendor/lib/README.md:3: 'logo.png' is an image of the repository",
                      problems[0])

    def test_the_light_variant_is_light_and_the_dark_one_dark(self):
        """Refuse a pair whose light file has a dark surface, or whose dark file a light one."""
        with tempfile.TemporaryDirectory() as directory:
            self.tree(directory, PICTURE)
            light, dark_file = (os.path.join(directory, "docs", "img", f"made-up-{variant}.svg")
                                for variant in ("light", "dark"))
            self.assertEqual(figure_problems(directory)[0], [])
            # The same dark figure twice.
            shutil.copyfile(dark_file, light)
            problems = figure_problems(directory)[0]
            self.assertEqual(len(problems), 1, problems)
            self.assertIn("docs/img/made-up-light.svg: its surface #0d1117 is dark", problems[0])
            self.assertIn("the light variant needs a light surface", problems[0])
            # The two exchanged.
            with open(dark_file, "w", encoding="utf-8") as file:
                file.write(GOOD)
            problems = figure_problems(directory)[0]
            self.assertEqual(len(problems), 2, problems)
            self.assertIn("docs/img/made-up-dark.svg: its surface #ffffff is light", problems[0])
            self.assertIn("the dark variant needs a dark surface", problems[0])

    def test_figure_files_come_in_pairs_of_svg(self):
        with tempfile.TemporaryDirectory() as directory:
            self.tree(directory, PICTURE, figures={"made-up-light.svg": GOOD})
            problems, files = figure_problems(directory)
            self.assertEqual(files, 1)
            self.assertEqual(len(problems), 1, problems)
            self.assertIn("the other variant, docs/img/made-up-dark.svg, is missing", problems[0])
        with tempfile.TemporaryDirectory() as directory:
            self.tree(directory, PICTURE, figures={**self.FIGURES, "chart.svg": GOOD,
                                                   "photo-dark.png": GOOD})
            problems, files = figure_problems(directory)
            self.assertEqual(files, 4)
            self.assertEqual(len(problems), 2, problems)
            for problem in problems:
                self.assertIn("not NAME-light.svg or NAME-dark.svg", problem)

    def test_build_trees_and_ignored_directories_are_not_searched(self):
        with tempfile.TemporaryDirectory() as directory:
            self.tree(directory, PICTURE)
            for folder, marker in (("build-x", "CMakeCache.txt"), ("out", None), (".hidden", None),
                                   (os.path.join("docs", "more"), None), (".github", None)):
                os.makedirs(os.path.join(directory, folder))
                with open(os.path.join(directory, folder, "NOTES.md"), "w") as file:
                    file.write("![alone](made-up-dark.svg)\n")
                if marker:
                    open(os.path.join(directory, folder, marker), "w").close()
            with open(os.path.join(directory, ".gitignore"), "w") as file:
                file.write("/out/\n*.pyc\n")
            self.assertEqual(markdown_files(directory),
                             [".github/NOTES.md", "README.md", "docs/more/NOTES.md"])
            self.assertEqual(len(markdown_problems(directory)[0]), 2)


if __name__ == "__main__":
    unittest.main()
