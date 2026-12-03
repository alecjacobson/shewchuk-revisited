#!/usr/bin/env python3
"""Every figure can be read on a page of any colour (ctest: bench.figures).

A figure is two SVG files under docs/img, NAME-light.svg and NAME-dark.svg,
written by a tool. A page shows the one that matches the reader's colour
scheme, but either file is also seen on a page of the other colour: opened by
itself (GitHub puts an image file on a light checkerboard in its dark themes
too, a browser tab is white), in the image diff of a pull request, and in
viewers that ignore the sources of a <picture> element and show its <img>. So
each file carries its own background. For every SVG under docs/img:

  - the first element drawn is an opaque rectangle that covers the whole
    viewBox, its corners rounded by at most MAX_CORNER user units: the surface;
  - all text has a WCAG contrast ratio of at least 4.5:1 against the surface;
  - every mark, which is everything else that is drawn (bars, legend
    swatches), has at least 3:1 against it;
  - nothing takes a colour from the page: no currentColor, no opacity below 1;
  - colours are written as #rrggbb, and the file has nothing this test cannot
    evaluate (a style sheet, a gradient, an embedded image, a filter). Such a
    file fails; it is not skipped.

Exempt from the two contrast rules, by what they are and not by their colour:

  - grid lines and axis lines: a straight horizontal or vertical line with a
    stroke at most RULE_WIDTH user units wide. They are decoration; the
    figures write every value next to its mark;
  - the border of the surface, which is the stroke of that rectangle, as thin.

For every Markdown file: an image that is a file of the repository is one of
these figures and is shown through a <picture> element with a <source> for
the dark colour scheme, a <source> for the light one and an <img> with an alt
text. A reference to one variant alone fails. Images at other addresses
(http) are not checked, except that a NAME-light or NAME-dark file outside a
<picture> fails wherever it is.

The contrast ratio is computed here from the sRGB values (WCAG 2: relative
luminance). What this test cannot see is a rendering: text is measured
against the surface, so text placed on top of a mark, labels that collide and
text under a rounded corner pass. Look at the files. Standard library only;
the made-up figures and pages at the end show that each rule can fail.
"""
import fnmatch
import os
import re
import tempfile
import unittest
import urllib.parse
import xml.etree.ElementTree as ElementTree

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FIGURES = "docs/img"
TEXT_RATIO, MARK_RATIO = 4.5, 3.0
MAX_CORNER = 12.0   # user units
RULE_WIDTH = 1.0    # user units

NAMESPACE = "http://www.w3.org/2000/svg"
SVG = "{" + NAMESPACE + "}"
SHAPES = {"rect", "path", "circle", "ellipse", "line", "polyline", "polygon"}
TEXT = {"text", "tspan"}
NOT_DRAWN = {"title", "desc", "metadata"}
INHERITED = ("fill", "stroke", "stroke-width")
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


def svg_problems(text, name):
    """What keeps one SVG file from being legible on a page of any colour: a list of sentences."""
    problems = []
    faint = {}      # text colour below TEXT_RATIO: the texts that have it

    def problem(sentence):
        if f"{name}: {sentence}" not in problems:
            problems.append(f"{name}: {sentence}")

    def paint(value, what):
        """A paint as "#rrggbb", or None for "none"; anything else is a problem (and None)."""
        value = value.strip()
        if value == "none":
            return None
        if HEX.fullmatch(value):
            return value.lower()
        if value.lower() == "currentcolor":
            problem(f"{what} is currentColor: it takes its colour from the page")
        else:
            problem(f"{what} is {value!r}: this test evaluates colours written as #rrggbb")
        return None

    def declared(tag, own):
        """Report what an element declares that lets the page through or cannot be evaluated."""
        for key in OPACITIES:
            if key in own:
                try:
                    value = own[key].strip()
                    opaque = (float(value[:-1]) / 100 if value.endswith("%") else float(value)) == 1
                except ValueError:
                    opaque = False
                if not opaque:
                    problem(f"<{tag}> has {key} {own[key]!r}: what is behind it shows through")
        for key in NOT_EVALUATED:
            if key in own:
                problem(f"<{tag}> has {key} {own[key]!r}: this test does not evaluate it")

    def below(colour, surface, ratio):
        return colour is not None and surface is not None and contrast(colour, surface) < ratio

    def visit(element, inherited, surface):
        tag = element.tag[len(SVG):] if element.tag.startswith(SVG) else element.tag
        if tag in NOT_DRAWN:
            return
        if tag not in SHAPES and tag not in TEXT and tag != "g":
            problem(f"<{tag}> is not evaluated by this test")
            return
        own = properties(element)
        declared(tag, own)
        state = {**inherited, **{key: own[key] for key in INHERITED if key in own}}
        if tag in TEXT:
            characters = (element.text or "") + "".join(child.tail or "" for child in element)
            characters = " ".join(characters.split())
            if characters:
                # In ASCII: a console that cannot print an arrow must not hide the report.
                shown = characters[:40].encode("ascii", "backslashreplace").decode("ascii")
                what = f'the text "{shown}"'
                fill = paint(state["fill"], f"the fill of {what}")
                if state["fill"].strip() == "none":
                    problem(f"{what} has no fill")
                if state["stroke"].strip() != "none":
                    problem(f"{what} has a stroke: this test does not evaluate outlined text")
                if below(fill, surface, TEXT_RATIO):
                    faint.setdefault(fill, []).append(shown)
        elif tag in SHAPES:
            stroke = paint(state["stroke"], f"the stroke of a <{tag}>")
            try:
                thin = float(state["stroke-width"]) <= RULE_WIDTH
            except ValueError:
                problem(f"a <{tag}> has the stroke-width {state['stroke-width']!r}: not a number")
                thin = False
            if stroke is not None and thin and is_straight(tag, own):
                return      # a grid line or an axis line: decoration, exempt
            # A <line> has no interior; the fill of every other shape is drawn (black if unset).
            fill = None if tag == "line" else paint(state["fill"], f"the fill of a <{tag}>")
            for colour, part in ((fill, "fill"), (stroke, "stroke")):
                if below(colour, surface, MARK_RATIO):
                    problem(f"a mark (<{tag}>, {part} {colour}) has "
                            f"{contrast(colour, surface):.2f}:1 against the surface {surface}: "
                            f"marks need {MARK_RATIO:g}:1")
            return
        for child in element:
            visit(child, state, surface)

    try:
        root = ElementTree.fromstring(text)
    except ElementTree.ParseError as error:
        return [f"{name}: not well-formed XML ({error})"]
    if root.tag != SVG + "svg":
        return [f"{name}: the root element is not <svg> of the SVG namespace"]
    try:
        left, top, width, height = (float(value) for value in
                                    root.get("viewBox", "").replace(",", " ").split())
    except ValueError:
        return [f"{name}: no viewBox of four numbers"]
    own = properties(root)
    declared("svg", own)
    state = {"fill": "#000000", "stroke": "none", "stroke-width": "1"}
    state.update({key: own[key] for key in INHERITED if key in own})

    # The surface: the first element that is drawn.
    drawn = [child for child in root if child.tag[len(SVG):] not in NOT_DRAWN]
    surface = None
    if not drawn or drawn[0].tag != SVG + "rect":
        problem("no surface: the first element drawn must be an opaque <rect> that covers the "
                "whole viewBox, or the figure depends on the colour of the page")
    else:
        own = properties(drawn[0])
        declared("rect", own)
        mine = {**state, **{key: own[key] for key in INHERITED if key in own}}
        surface = paint(mine["fill"], "the fill of the surface")
        if mine["fill"].strip() == "none":
            problem("the surface (the first element drawn) has no fill")
        border = paint(mine["stroke"], "the border of the surface")
        try:
            half = float(mine["stroke-width"]) / 2 if border is not None else 0.0
            if 2 * half > RULE_WIDTH:
                problem(f"the border of the surface is {2 * half:g} wide, more than "
                        f"{RULE_WIDTH:g}: it is not the colour that text and marks are "
                        "measured against")
            x, y = float(own.get("x", "0")), float(own.get("y", "0"))
            wide, high = float(own["width"]), float(own["height"])
            radius = max(float(own.get("rx", own.get("ry", "0"))),
                         float(own.get("ry", own.get("rx", "0"))))
        except (KeyError, ValueError):
            problem("the surface needs x, y, width, height and rx as plain numbers")
        else:
            if "transform" in own:
                problem("the surface has a transform: this test does not evaluate it")
            slack = 1e-9
            if (x - half > left + slack or y - half > top + slack
                    or x + wide + half < left + width - slack
                    or y + high + half < top + height - slack):
                problem(f"the surface (x {x:g}, y {y:g}, {wide:g} by {high:g}) does not cover the "
                        f"viewBox ({left:g} {top:g} {width:g} {height:g})")
            if radius > MAX_CORNER:
                problem(f"the corners of the surface are rounded by {radius:g}, more than "
                        f"{MAX_CORNER:g}: what is drawn there would lie on the page")
    # Everything else. A first <rect> was judged as the surface, whatever it is.
    for child in drawn[1 if drawn and drawn[0].tag == SVG + "rect" else 0:]:
        visit(child, state, surface)
    for colour, texts in faint.items():
        others = f" and {len(texts) - 1} more" if len(texts) > 1 else ""
        problem(f'text in {colour} ("{texts[0]}"{others}) has {contrast(colour, surface):.2f}:1 '
                f"against the surface {surface}: text needs {TEXT_RATIO:g}:1")
    return problems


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
        other = f"{match.group(1)}-{'dark' if match.group(2) == 'light' else 'light'}.svg"
        if other not in names:
            problems.append(f"{name}: the other variant, {other}, is missing")
        with open(os.path.join(root, *name.split("/")), encoding="utf-8") as file:
            problems += svg_problems(file.read(), name)
    return problems, len(names)


def markdown_files(root):
    """The Markdown files of a tree, as paths from its root with forward slashes.

    Not searched: build trees (a directory with a CMakeCache.txt), hidden
    directories other than .github, and the top-level directories that the
    .gitignore of the tree names (/out/, /build*/).
    """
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
ELSEWHERE = re.compile(r"[A-Za-z][A-Za-z0-9+.-]*:|//")


def blank(match):
    """The matched text with everything but its line breaks replaced by spaces."""
    return re.sub(r"[^\n]", " ", match.group(0))


def rendered(text):
    """A Markdown text without its comments, code blocks and code spans; line numbers stay."""
    text = re.sub(r"<!--.*?-->", blank, text, flags=re.S)
    lines, fence = [], None
    for line in text.split("\n"):
        marker = re.match(r" {0,3}(`{3,}|~{3,})", line)
        if fence is None and marker:
            fence = marker.group(1)
            line = ""
        elif fence is not None:
            if marker and marker.group(1).startswith(fence) and not line.strip().strip(fence[0]):
                fence = None
            line = ""
        lines.append(line)
    return re.sub(r"`+[^`\n]+`+", blank, "\n".join(lines))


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
        path = address_path(address)
        base = root if path.startswith("/") else os.path.dirname(os.path.join(root, page))
        file = os.path.abspath(os.path.join(base, path.lstrip("/")))
        return not (os.path.isfile(file) and os.path.commonpath([file, figures]) == figures)

    for page in markdown_files(root):
        with open(os.path.join(root, *page.split("/")), encoding="utf-8") as file:
            text = rendered(file.read())

        def line_of(position):
            return f"{page}:{text.count(chr(10), 0, position) + 1}"

        # The <picture> elements.
        for block in re.finditer(r"<picture\b[^>]*>.*?</picture\s*>", text, re.S | re.I):
            pictures += 1
            where = f"{line_of(block.start())}: the <picture>"
            sources = {}
            for tag in re.finditer(r"<source\b([^>]*)>", block.group(0), re.I):
                found = attributes(tag.group(1))
                scheme = SCHEME.search(found.get("media", ""))
                if scheme:
                    sources.setdefault(scheme.group(1).lower(), found.get("srcset", "").strip())
            images = [attributes(tag.group(1))
                      for tag in re.finditer(r"<img\b([^>]*)>", block.group(0), re.I)]
            figure = set()
            for scheme in ("dark", "light"):
                if scheme not in sources:
                    problems.append(f"{where} has no <source> for (prefers-color-scheme: {scheme})")
                    continue
                address = sources[scheme]
                match = re.fullmatch(rf"(.+)-{scheme}\.svg", address_path(address))
                if match is None:
                    problems.append(f"{where}: the source for the {scheme} scheme is "
                                    f"{address!r}, not one file NAME-{scheme}.svg")
                else:
                    figure.add(match.group(1))
                    if not_a_figure(page, address):
                        problems.append(f"{where}: {address!r} is not a file under {FIGURES}")
            if len(figure) > 1:
                problems.append(f"{where}: its two sources are not the two variants of one figure")
            if len(images) != 1:
                problems.append(f"{where} has {len(images)} <img> elements: it needs one")
            else:
                if not images[0].get("alt", "").strip():
                    problems.append(f"{where}: its <img> has no alt text")
                shown = images[0].get("src", "").strip()
                if len(sources) == 2 and shown not in sources.values():
                    problems.append(f"{where}: its <img> shows {shown!r}, which is not one of "
                                    "its two sources")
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
        print(f"{pictures} <picture> elements in {len(pages)} Markdown files checked")

    def test_a_committed_figure_without_its_surface_fails(self):
        """Each committed figure, with its first drawn element removed, is refused."""
        ElementTree.register_namespace("", NAMESPACE)
        for name, text in self.committed().items():
            root = ElementTree.fromstring(text)
            root.remove(next(child for child in root if child.tag[len(SVG):] not in NOT_DRAWN))
            problems = svg_problems(ElementTree.tostring(root, encoding="unicode"), name)
            self.assertTrue(any("no surface" in problem for problem in problems), (name, problems))

    def test_a_committed_figure_on_the_other_surface_fails(self):
        """Each committed figure, drawn on the surface of its other variant, has unreadable text."""
        texts = self.committed()
        surface = {name: re.search(r'<rect [^>]*fill="(#[0-9a-f]{6})"', text).group(1)
                   for name, text in texts.items()}
        for name, text in texts.items():
            match = VARIANT.fullmatch(name)
            other = f"{match.group(1)}-{'dark' if match.group(2) == 'light' else 'light'}.svg"
            swapped = text.replace(f'fill="{surface[name]}"', f'fill="{surface[other]}"', 1)
            problems = svg_problems(swapped, name)
            self.assertTrue(any("text needs" in problem for problem in problems), (name, problems))


# --- The rules can fail: made-up figures and pages

GOOD = """<svg xmlns="http://www.w3.org/2000/svg" viewBox="-16 -16 232 132" width="232" height="132">
<title>A made-up figure</title>
<rect x="-15.5" y="-15.5" width="231" height="131" rx="6" fill="#ffffff" stroke="#d1d9e0"/>
<text x="0" y="14" font-weight="600" fill="#191919">Title</text>
<rect x="150" y="4" width="11" height="11" rx="2" fill="#257de0"/>
<text x="167" y="14" fill="#666666">series</text>
<path d="M100 30V90" stroke="#e7e7e7"/>
<path d="M20 34h56a4 4 0 0 1 4 4v2a4 4 0 0 1 -4 4h-56z" fill="#257de0"/>
<text x="85" y="43"><tspan fill="#191919">3.0x</tspan><tspan dx="4" fill="#666666">12 to 4</tspan></text>
<path d="M20 30V90" stroke="#c2c2c2"/>
</svg>
"""
SURFACE = '<rect x="-15.5" y="-15.5" width="231" height="131" rx="6" fill="#ffffff" stroke="#d1d9e0"/>'
PICTURE = """<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/img/made-up-dark.svg">
  <source media="(prefers-color-scheme: light)" srcset="docs/img/made-up-light.svg">
  <img src="docs/img/made-up-light.svg" width="232" alt="A made-up figure.">
</picture>
"""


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

    def test_text_with_too_little_contrast(self):
        # 4.48:1 against white: just below.
        self.refused('fill="#666666">series', 'fill="#777777">series', '"series"', "4.48:1",
                     "text needs 4.5:1")
        self.refused('<tspan dx="4" fill="#666666">', '<tspan dx="4" fill="#999999">',
                     '"12 to 4"', "2.85:1")
        # The ink of the dark variant on the surface of the light one.
        self.refused('fill="#191919">Title', 'fill="#efefef">Title', '"Title"', "1.15:1")

    def test_text_without_a_fill_is_black(self):
        """Text with no fill anywhere is drawn black: legible on white, not on a dark surface."""
        self.assertEqual(self.problems(' fill="#666666">series', ">series"), [])
        dark = GOOD.replace('fill="#ffffff" stroke="#d1d9e0"', 'fill="#0d1117" stroke="#3d444d"')
        dark = dark.replace(' fill="#666666">series', ">series")
        problems = svg_problems(dark, "made-up.svg")
        self.assertTrue(any('text in #000000 ("series")' in problem for problem in problems),
                        problems)

    def test_text_that_takes_its_colour_from_the_page(self):
        self.refused('fill="#666666">series', 'fill="currentColor">series', "currentColor")
        self.refused('fill="#666666">series', 'fill="#666666" fill-opacity="0.6">series',
                     "fill-opacity", "shows through")
        self.refused('fill="#666666">series', 'fill="#666666" opacity="0.6">series', "opacity")
        self.refused('fill="#666666">series', 'style="fill: #666666; opacity: 50%">series',
                     "opacity")
        self.refused('fill="#666666">series', 'fill="rgba(0,0,0,0.6)">series', "#rrggbb")

    def test_a_mark_with_too_little_contrast(self):
        # A legend swatch and a bar: 2.05:1 against white.
        self.refused('rx="2" fill="#257de0"', 'rx="2" fill="#f2a600"', "<rect>", "2.05:1",
                     "marks need 3:1")
        self.refused('v2a4 4 0 0 1 -4 4h-56z" fill="#257de0"',
                     'v2a4 4 0 0 1 -4 4h-56z" fill="#f2a600"', "<path>", "2.05:1")
        # A mark is held to 3:1, not to the 4.5:1 of text: 4.13:1 passes.
        self.assertLess(contrast("#257de0", "#ffffff"), TEXT_RATIO)

    def test_grid_and_axis_lines_are_exempt_and_nothing_else_is(self):
        """A thin straight line is a rule; a thick, slanted or bent line is a mark."""
        grid = '<path d="M100 30V90" stroke="#e7e7e7"/>'
        self.assertLess(contrast("#e7e7e7", "#ffffff"), MARK_RATIO)
        for rule in ('<path d="M100 30H90" stroke="#e7e7e7"/>',
                     '<path d="M100 30L100 90" stroke="#e7e7e7"/>',
                     '<path d="M100,30 l0,60" stroke="#e7e7e7" stroke-width="0.5"/>',
                     '<line x1="100" y1="30" x2="100" y2="90" stroke="#e7e7e7"/>'):
            self.assertEqual(self.problems(grid, rule), [], rule)
        for mark in ('<path d="M100 30V90" stroke="#e7e7e7" stroke-width="2"/>',
                     '<path d="M100 30L140 90" stroke="#e7e7e7"/>',
                     '<path d="M100 30V90H140" stroke="#e7e7e7" fill="none"/>',
                     '<line x1="100" y1="30" x2="140" y2="90" stroke="#e7e7e7"/>',
                     '<rect x="100" y="30" width="1" height="60" fill="#e7e7e7"/>'):
            self.refused(grid, mark, "a mark", "1.24:1")
        # A rule still may not take its colour from the page.
        self.refused(grid, '<path d="M100 30V90" stroke="currentColor"/>', "currentColor")
        self.refused(grid, '<path d="M100 30V90" stroke="#e7e7e7" stroke-opacity="0.5"/>',
                     "shows through")

    def test_what_cannot_be_evaluated_fails(self):
        self.refused('<text x="0"', '<style>text { fill: #ffffff }</style><text x="0"', "<style>",
                     "not evaluated")
        self.refused('<rect x="150"', '<rect filter="url(#blur)" x="150"', "filter")
        self.refused('rx="2" fill="#257de0"', 'rx="2" fill="url(#gradient)"', "#rrggbb")
        without = GOOD.replace('viewBox="-16 -16 232 132" ', "")
        self.assertEqual(svg_problems(without, "made-up.svg"),
                         ["made-up.svg: no viewBox of four numbers"])
        self.assertEqual(len(svg_problems(GOOD.replace("</svg>", ""), "made-up.svg")), 1)


class BrokenPages(unittest.TestCase):
    """A made-up page passes, and each way of showing a figure wrongly is reported."""

    def tree(self, directory, page, figures=("made-up-light.svg", "made-up-dark.svg")):
        os.makedirs(os.path.join(directory, "docs", "img"))
        dark = GOOD.replace('fill="#ffffff" stroke="#d1d9e0"', 'fill="#0d1117" stroke="#3d444d"')
        dark = (dark.replace("#191919", "#efefef").replace("#666666", "#9c9c9c")
                .replace("#257de0", "#338ced"))
        for name in figures:
            with open(os.path.join(directory, "docs", "img", name), "w", encoding="utf-8") as file:
                file.write(dark if "dark" in name else GOOD)
        with open(os.path.join(directory, "README.md"), "w", encoding="utf-8") as file:
            file.write(page)

    def pages(self, page, **how):
        with tempfile.TemporaryDirectory() as directory:
            self.tree(directory, page, **how)
            figures, _ = figure_problems(directory)
            self.assertEqual(figures, [])
            return markdown_problems(directory)[0]

    def refused(self, page, *words):
        problems = self.pages(page)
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
                     "not one of its two sources")
        self.refused(PICTURE.replace(' alt="A made-up figure."', ""), "no alt text")
        self.refused(PICTURE.replace(' alt="A made-up figure."', ' alt=" "'), "no alt text")
        problems = self.pages(PICTURE.replace('srcset="docs/img/made-up-dark.svg"',
                                              'srcset="docs/made-up-dark.svg"'))
        self.assertEqual(len(problems), 2, problems)
        self.assertIn("'docs/made-up-dark.svg' is not a file under docs/img", problems[0])
        self.assertIn("not the two variants of one figure", problems[1])

    def test_an_image_that_is_not_a_figure(self):
        self.refused("![A screenshot.](docs/screenshot.png)\n", "not a figure")
        # Images at other addresses are not checked.
        self.assertEqual(self.pages(PICTURE + "\n![A badge.](https://example.org/badge.svg)\n"), [])

    def test_code_and_comments_are_not_references(self):
        page = (PICTURE + "\nWrite `![alt](docs/img/made-up-light.svg)` and not\n\n```html\n"
                '<img src="docs/img/made-up-dark.svg">\n```\n\n'
                "<!-- ![old](docs/img/made-up-dark.svg) -->\n")
        self.assertEqual(self.pages(page), [])

    def test_figure_files_come_in_pairs_of_svg(self):
        with tempfile.TemporaryDirectory() as directory:
            self.tree(directory, PICTURE, figures=("made-up-light.svg",))
            problems, files = figure_problems(directory)
            self.assertEqual(files, 1)
            self.assertEqual(len(problems), 1, problems)
            self.assertIn("the other variant, docs/img/made-up-dark.svg, is missing", problems[0])
        with tempfile.TemporaryDirectory() as directory:
            self.tree(directory, PICTURE, figures=("made-up-light.svg", "made-up-dark.svg",
                                                   "chart.svg", "photo-dark.png"))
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
