#!/usr/bin/env python3
"""Source-coverage gate: what of the shipped library does the quick tier not execute?

    tools/coverage_gate.py verify                 # the list against the sources; builds nothing
    tools/coverage_gate.py run --build DIR        # measure, and compare with the list: the gate
    tools/coverage_gate.py run --build DIR --update
    tools/coverage_gate.py run --build DIR --reuse [--tests EXPR] [--not-tests EXPR]
    tools/coverage_gate.py run --build DIR --reuse --by-test
    tools/coverage_gate.py run --build DIR --reuse --who TEXT
    tools/coverage_gate.py controls --build DIR   # negative controls, on the profiles of a run

The gate is not a percentage. It is a list, tests/coverage/uncovered.json:
every function, line and outcome of a condition of the shipped library's
sources (src/) that the quick tier does not execute, each with the reason
why. `run` fails if something is not executed that is not on the list (new
code without a test, or a test that was lost), and if something on the list
is executed or is no longer in the source (the list has to follow).
docs/testing.md, "Source coverage", says how to read a failure.

WHAT IS MEASURED. A build tree configured with -DSHEWCHUK_COVERAGE=ON
(tests/coverage/CMakeLists.txt; clang) compiles the two objects of the
shipped library, and nothing else, with clang's source-based coverage
(-fprofile-instr-generate -fcoverage-mapping): the same sources, macros and
floating-point flags as the library that ships, not one of its test-only
builds. `run` runs every test of that tree, one ctest process per test with a
profile directory of its own, merges the profiles (llvm-profdata) and asks
llvm-cov for the counts of the two objects. The tests that the list names
under "excluded_tests" are not run, each for the reason given there: a test
of the object code itself, which the counters change; and the tests that
call the predicates outside the floating-point environment of the contract,
where what the library executes is not tested code. Benchmarks are not run
either. A test that fails in the tree fails the gate.

The counters are those of the source, placed before the optimizer runs: an
inlined function is counted as the function it is in the source, and every
instantiation of a template has counters of its own.

WHAT LLVM-COV DOES NOT KNOW. clang writes counters, and the record that
llvm-cov reads, for the functions it makes code for and for the plain
functions it does not emit. It writes nothing for a function template or a
member of a class template that the translation unit never instantiates, and
nothing for a lambda that nothing calls: llvm-cov has no count for their
lines and does not report them. So the script finds the function bodies
itself, in the tokens that clang reads (`-Xclang -dump-tokens` with the
compile command of each object: what the preprocessor keeps, with the macros
expanded), and a body that llvm-cov has no record for is an item. The scan
is checked against llvm-cov in every measurement: a function that llvm-cov
has counts for and the scan did not find ends the run (exit status 2).

WHAT IS AN ITEM. From the counts and the bodies the script makes items, and
the list has the same items:

  not compiled    a function that the compiler makes no code for: a template
                  that nothing instantiates, a member of a class template
                  that nothing uses (also a copy constructor whose every
                  copy the compiler leaves out), a lambda that nothing calls.
  not called      a function that has code and is never entered, in any
                  instantiation. Its lines and conditions are not listed
                  again.
  instantiation   one instantiation of a template that is never entered while
                  another one is (a tier of the integer stage, say).
  lines           a run of consecutive lines with code that are never
                  executed, in a function that is entered. A line counts as
                  executed if any instantiation of its function, or any
                  expansion of its macro, executes it. Lines without code
                  (comments, braces, `else`) are not part of a run.
  branch          a condition that is evaluated and never has one of its two
                  outcomes ("never true", "never false"), again over all
                  instantiations and expansions. A condition that is never
                  evaluated is on a line that is not executed, and is not
                  listed again.
  region          a part of an executed line that is never executed, where no
                  condition of that line says so already.

What one instantiation or one expansion never does while another does is
not an item; the result file lists it ("in_one_instantiation_or_expansion_only").

HOW AN ITEM IS NAMED. Not by a line number. By its file, its function (the
name; and the declaration as it stands in the source where the file has two
functions of that name) or its macro, and the text of the lines or of the
condition, without comments and with white space collapsed. Where that text
stands more than once in the function, "occurrence" says which one is meant
(1 for the first). An edit elsewhere in the file, also of an equal line in
another function, leaves an entry valid; an edit of the line itself, of the
name of the function or, where the item has a "signature", of the
declaration makes the entry one that names nothing, and `verify` (the test
coverage.list, in every build) fails: it looks for the text of an item
between the braces of the function the item names, which it finds in the
text of the file without a compiler.

PLATFORMS. An entry without "platforms" holds on every platform the list was
recorded on (linux-x86_64: the leg of the CI; macos-arm64: the development
machine). One with "platforms" holds on those only: what the function that
reports the floating-point environment executes depends on the processor.
On any other platform `run` stops and says so.

UPDATING THE LIST. `run --update` rewrites the list from the measurement: an
item that is executed now, or that is gone from the source, is removed, and
a new one is added as an entry with an empty category and reason. The gate
and `verify` reject an entry without a reason, so the update is finished by
hand: add the test that reaches the code, or write down why there is none.
The same proposal is written next to the result (--result) whenever the gate
fails, so that it can be taken from the artifact of the CI job.

LOOKING FURTHER, without running a test again (--reuse: the profiles of the
last whole run, which are read only with the objects that the tests of that
run executed; after a build the tests have to run again). --tests and
--not-tests say what the gate would say of a part of the tier: without a
group of tests, or of one test alone. --by-test prints what each test
executes and what it alone executes. --who TEXT prints which tests enter the
functions whose name contains TEXT, and with which outcomes of their
conditions.

`controls` changes one side of the comparison at a time, on the profiles of
the last run, and passes only if the gate then reports exactly that change:
an entry taken off the list, an entry for a line that is executed, the tests
left out that execute what the fewest tests execute, and llvm-cov's records
of one template taken away (what a template that nothing instantiates looks
like). It also compares the count this script gives every line with
llvm-cov's own line view, and it runs the test that calls the library from
several threads ten times and requires the same lines and outcomes every
time (the counters are atomic for that reason, -fprofile-update=atomic:
without it such a test loses updates).

Exit status: 0 the measurement and the list agree (verify: the list is well
formed and names what the sources contain; controls: every control passed);
1 they do not, or a test failed; 2 nothing was measured: usage, a tree that
is not a coverage tree or a platform the list was not recorded on, a tool
that failed or warned (llvm-cov, llvm-profdata, clang, ctest), profiles that
are empty or not of the objects of the tree, or an error of this script. A
status of 2 says nothing about the tests.
"""
import argparse
import concurrent.futures
import copy
import hashlib
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
import time
import traceback

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_LIST = os.path.join(ROOT, "tests", "coverage", "uncovered.json")
TREE_FILE = os.path.join("tests", "coverage", "coverage_tree.json")

# Where the gate has been run and its list recorded.
PLATFORMS = ("linux-x86_64", "macos-arm64")

# The reasons an item may be on the list for. The text is what `verify`
# prints next to the counts.
CATEGORIES = {
    "compile-time": "evaluated by the compiler only (a static_assert): the derivation as code",
    "unreachable": "no input reaches it, by an argument that the entry states",
    "other-platform": "executed only on another processor or with another compiler",
    "deep-tier": "reached by the deep tier and not by the quick one",
    "defensive": "kept for a caller the library does not have, or for an invariant that holds",
    "not-yet": "reachable, and no test of the quick tier reaches it yet",
}

# The files the gate is about: the sources of the shipped library. The inline
# wrappers of the public header are compiled into the caller, not into the
# library; they are reported and not gated.
GATED_PREFIX = "src/"


class GateError(Exception):
    """A usage error or a tree the script cannot measure: exit status 2."""


# --- Text --------------------------------------------------------------------

def collapse(text):
    return " ".join(text.split())


def without_line_comment(line):
    """The line without a trailing // comment (a // inside a string stays)."""
    in_string = None
    index = 0
    while index < len(line):
        char = line[index]
        if in_string:
            if char == "\\":
                index += 1
            elif char == in_string:
                in_string = None
        elif char in "\"'":
            in_string = char
        elif char == "/" and line[index + 1:index + 2] == "/":
            return line[:index]
        index += 1
    return line


def code_text(line):
    """What an item records of a source line: no trailing comment, no line
    continuation, white space collapsed."""
    text = without_line_comment(line).rstrip()
    if text.endswith("\\"):
        text = text[:-1]
    return collapse(text)


_NO_CODE = re.compile(r"[{}();\s]*(else)?[{}();\s]*")


def has_code(text):
    """Is this (code_text of a line) something that can be executed? Braces,
    `else` and block comments are not."""
    if text.startswith(("/*", "* ")) or text == "*" or text.endswith("*/"):
        return False
    return not _NO_CODE.fullmatch(text)


class Source:
    """One source file: its lines, and the texts the items are named by."""

    def __init__(self, root, relative):
        self.relative = relative
        with open(os.path.join(root, relative), encoding="utf-8") as handle:
            self.lines = handle.read().split("\n")
        self.texts = [code_text(line) for line in self.lines]
        self.collapsed = collapse(" ".join(self.texts))
        self._functions = None

    def text(self, line):
        return self.texts[line - 1] if 1 <= line <= len(self.texts) else ""

    def span(self, line1, column1, line2, column2):
        """The source between two positions (1-based, the end excluded),
        white space collapsed."""
        if line1 == line2:
            return collapse(self.lines[line1 - 1][column1 - 1:column2 - 1])
        parts = [self.lines[line1 - 1][column1 - 1:]]
        parts += self.lines[line1:line2 - 1]
        parts.append(self.lines[line2 - 1][:column2 - 1])
        return collapse(" ".join(code_text(part) for part in parts))

    def declaration(self, line, column):
        """The declaration of the function whose body starts at (line,
        column): the text from the end of what precedes the declaration to
        the body, white space collapsed."""
        parts = [code_text(self.lines[line - 1][:column - 1])]
        index = line - 1
        while index >= 1:
            text = self.texts[index - 1]
            if (not text or text.startswith(("#", "/*", "*")) or
                    text.endswith(("*/", ";", "{", "}"))):
                break
            parts.append(text)
            index -= 1
        return collapse(" ".join(reversed(parts)))

    def macro_at(self, line):
        """The name of the macro whose definition this line is part of."""
        index = line
        while index > 1 and self.lines[index - 2].rstrip().endswith("\\"):
            index -= 1
        match = re.match(r"\s*#\s*define\s+(\w+)", self.lines[index - 1])
        return match.group(1) if match else None

    def macro_range(self, name):
        for index, line in enumerate(self.lines):
            match = re.match(r"\s*#\s*define\s+(\w+)", line)
            if match and match.group(1) == name:
                last = index
                while self.lines[last].rstrip().endswith("\\"):
                    last += 1
                return index + 1, last + 1
        return None

    def functions(self):
        """The functions that the text of this file defines, found without a
        compiler: in every branch of every #if, and none that a macro
        writes. What `verify` looks an entry's function up in."""
        if self._functions is None:
            self._functions = [
                Function(self, body)
                for body in function_bodies(tokens_of_text("\n".join(self.lines), self.relative))]
        return self._functions

    def text_between(self, first, last):
        """The code of the lines first to last, white space collapsed."""
        return collapse(" ".join(self.texts[first - 1:last]))


_NOT_A_NAME = {"decltype", "noexcept", "alignas", "sizeof", "__attribute__", "defined", "if",
               "while", "for", "switch", "return"}


def name_of_declaration(declaration):
    """The name of the function a declaration declares: the first identifier
    that a parenthesis follows."""
    text = declaration
    while text.startswith("template"):
        depth = 0
        for index, char in enumerate(text):
            if char == "<":
                depth += 1
            elif char == ">":
                depth -= 1
                if depth == 0:
                    text = text[index + 1:].lstrip()
                    break
        else:
            break
    for match in re.finditer(r"([A-Za-z_]\w*)\s*\(", text):
        if match.group(1) not in _NOT_A_NAME:
            return match.group(1)
    return None


# --- Function bodies -----------------------------------------------------------
#
# llvm-cov has counts for a function only if the compiler made a record for
# it: code, or the record of a function that is never emitted. For a function
# template or a member of a class template that the translation unit never
# instantiates, and for a lambda that nothing calls, clang writes neither, so
# llvm-cov does not know that the function exists and its lines have no count
# at all. The script therefore finds the function bodies itself, in the
# tokens of the translation units, and a body that llvm-cov has no record for
# is an item ("not_compiled").
#
# The tokens come from one of two places. In a coverage tree: from clang
# (`-Xclang -dump-tokens` with the tree's own compile command), so they are
# what the preprocessor keeps, with macros expanded. Without a compiler
# (`verify`): from the text of one source file, with every branch of every
# #if and no macro expanded, which is enough to find the function that an
# entry names. One scan reads both.
#
# A token is (kind, text, file, line, column, spelled): the kind as clang
# names it; the place where the token is expanded; and, for a token that a
# macro writes, the place where it is spelled.

_KEYWORDS = frozenset("""
    alignas alignof asm auto bool break case catch char char8_t char16_t char32_t class
    co_await co_return co_yield concept const consteval constexpr constinit const_cast
    continue decltype default delete do double dynamic_cast else enum explicit export extern
    false float for friend goto if inline int long mutable namespace new noexcept nullptr
    operator private protected public register reinterpret_cast requires return short signed
    sizeof static static_assert static_cast struct switch template this thread_local throw
    true try typedef typeid typename union unsigned using virtual void volatile wchar_t while
    """.split())
_KEYWORD_KINDS = {"__attribute__": "__attribute", "__attribute": "__attribute",
                  "__declspec": "__declspec", "_Alignas": "alignas", "__alignof__": "alignof",
                  "__typeof__": "typeof", "__typeof": "typeof", "typeof": "typeof"}
_PUNCTUATION = {"{": "l_brace", "}": "r_brace", "(": "l_paren", ")": "r_paren",
                "[": "l_square", "]": "r_square", ";": "semi", ":": "colon",
                "::": "coloncolon", ",": "comma", "=": "equal", "<": "less", ">": "greater",
                ">>": "greatergreater", "->": "arrow", "?": "question", "!": "exclaim",
                "&&": "ampamp", "||": "pipepipe"}
_LEX = re.compile(r"""
    (?P<comment>//[^\n]*|/\*.*?\*/)
  | (?P<raw>(?:u8|u|U|L)?R"(?P<delimiter>[^()\\\s]{0,16})\(.*?\)(?P=delimiter)")
  | (?P<string>(?:u8|u|U|L)?"(?:[^"\\\n]|\\.)*")
  | (?P<character>(?:u8|u|U|L)?'(?:[^'\\\n]|\\.)+')
  | (?P<number>\.?[0-9](?:[eEpP][+-]|[0-9A-Za-z_.'])*)
  | (?P<word>[A-Za-z_][A-Za-z_0-9]*)
  | (?P<punctuation><=>|<<=|>>=|\.\.\.|->\*|::|->|\+\+|--|<<|>>|<=|>=|==|!=|&&|\|\||
                    [-+*/%&|^]=|\#\#|[{}()\[\];:,=<>?!&*~+\-/%^|.\#])
  """, re.S | re.X)


_DIRECTIVE = re.compile(r"#[ \t]*(\w+)")
_CONDITIONALS = {"if": "#if", "ifdef": "#if", "ifndef": "#if", "elif": "#else",
                 "elifdef": "#else", "elifndef": "#else", "else": "#else", "endif": "#endif"}


def tokens_of_text(text, relative):
    """The tokens of a source file as it is written: no comment, none of the
    lines of a macro's definition, no macro expanded, and every branch of
    every #if, with a token for each #if, #else and #endif."""
    tokens = []
    line, line_start = 1, 0
    first_on_line = True
    position = 0
    length = len(text)
    while position < length:
        char = text[position]
        if char == "\n":
            line, line_start, first_on_line = line + 1, position + 1, True
            position += 1
            continue
        if char in " \t\r\f\v" or (char == "\\" and text[position + 1:position + 2] == "\n"):
            position += 1
            continue
        if char == "#" and first_on_line:
            # A directive, with the lines it is continued on. Of the
            # directives only the conditionals are tokens: the scan reads
            # every branch from the state in front of the #if.
            directive = _DIRECTIVE.match(text, position)
            if directive and directive.group(1) in _CONDITIONALS:
                tokens.append((_CONDITIONALS[directive.group(1)], directive.group(1), relative,
                               line, position - line_start + 1, None))
            end = text.find("\n", position)
            while end != -1 and text[end - 1] == "\\":
                end = text.find("\n", end + 1)
            end = length if end == -1 else end
            line += text.count("\n", position, end)
            line_start = text.rfind("\n", 0, end) + 1
            position = end
            continue
        match = _LEX.match(text, position)
        if not match:
            position += 1   # a character that is no token of C++
            continue
        first_on_line = first_on_line and match.lastgroup == "comment"
        spelling = match.group()
        if match.lastgroup == "word":
            kind = _KEYWORD_KINDS.get(spelling) or (
                spelling if spelling in _KEYWORDS else "identifier")
        elif match.lastgroup == "punctuation":
            kind = _PUNCTUATION.get(spelling, "punctuation")
        else:
            kind = {"comment": None, "number": "numeric_constant",
                    "character": "char_constant"}.get(match.lastgroup, "string_literal")
        if kind:
            tokens.append((kind, spelling, relative, line, position - line_start + 1, None))
        newlines = spelling.count("\n")
        if newlines:
            line += newlines
            line_start = position + spelling.rfind("\n") + 1
        position = match.end()
    return tokens


_DUMPED_TOKEN = re.compile(r"^(\S+) '(.*)'\t.*\tLoc=<(.*)>$")


def tokens_of_dump(text, relative_of):
    """The tokens that `clang -Xclang -dump-tokens` printed, one per line:
        identifier 'scale'	 [LeadingSpace]	Loc=<src/integer_stage.h:838:36>
    and, for a token that a macro writes,
        Loc=<where it is expanded <Spelling=where it is written>>.
    relative_of() makes a file name of the compiler the name the items use
    (None for a file outside the repository)."""
    def place(text):
        parts = text.rsplit(":", 2)
        if len(parts) != 3 or not parts[1].isdigit() or not parts[2].isdigit():
            return None, 0, 0
        return relative_of(parts[0]), int(parts[1]), int(parts[2])

    tokens = []
    for line in text.split("\n"):
        match = _DUMPED_TOKEN.match(line)
        if not match:
            continue
        kind, spelling, location = match.groups()
        expanded, separator, spelled = location.partition(" <Spelling=")
        tokens.append((kind, spelling) + place(expanded) +
                      (place(spelled[:-1]) if separator else None,))
    return tokens


class Body:
    """A function body that the scan of the tokens found: where its braces
    are."""

    def __init__(self, token, templated, introducer=None):
        self.file, self.line, self.column = token[2:5]
        self.spelled = token[5]     # where a macro writes the `{`, or None
        self.end = (self.line, self.column)
        self.templated = templated  # a template, a member of one, or a lambda
        # (line, column) of the `[` of a lambda; None for a function.
        self.introducer = introducer


# A `[` behind one of these starts a lambda or an attribute; behind a name, a
# `)` or a `]` it is a subscript.
_BEFORE_A_LAMBDA = frozenset(("l_paren", "comma", "equal", "l_brace", "r_brace", "semi", "colon",
                              "question", "return", "ampamp", "pipepipe", "exclaim"))
_NOT_IN_THE_HEAD_OF_A_LAMBDA = frozenset(("semi", "comma", "r_paren", "l_square", "r_square",
                                          "r_brace", "equal", "question", "colon", "eof"))


class _Lambda:
    """Follows a lambda expression token by token, from its `[`:
    [captures] <template parameters> (parameters) specifiers {"""

    def __init__(self, token):
        self.introducer = (token[3], token[4])
        self.in_captures = True
        self.depth = 1
        self.first = True

    def feed(self, kind):
        """"body" at the `{` of the lambda's body; "no" if this is no lambda
        after all; None to go on."""
        if self.in_captures:
            if (self.first and kind == "l_square") or kind in ("semi", "l_brace", "r_brace"):
                return "no"     # `[[`: an attribute
            self.first = False
            if kind == "l_square":
                self.depth += 1
            elif kind == "r_square":
                self.depth -= 1
                self.in_captures = self.depth > 0
            return None
        if self.depth:          # inside the parentheses of the head
            self.depth += (kind == "l_paren") - (kind == "r_paren")
            return None
        if kind == "l_paren":
            self.depth = 1
            return None
        if kind == "l_brace":
            return "body"
        return "no" if kind in _NOT_IN_THE_HEAD_OF_A_LAMBDA else None


# A parenthesized group behind one of these is the parameter list of a
# function; behind a keyword (alignas, decltype, noexcept, __attribute__,
# requires, catch) it is not.
_BEFORE_PARAMETERS = frozenset(("identifier", "greater"))


def _kind_of_block(declaration):
    """What a `{` opens that stands behind these tokens of a declaration at
    namespace or class scope: "namespace" (also a linkage specification),
    "class", "function", or "other" (an enumeration, an initializer). The
    second value says whether the declaration is a template."""
    # The tokens outside parentheses and brackets and outside the parameter
    # lists of `template <...>`; a parenthesized group is ("group", the kind
    # of the token in front of it).
    top = []
    depth = 0
    index, count = 0, len(declaration)
    while index < count:
        kind = declaration[index][0]
        if depth:
            depth += (kind in ("l_paren", "l_square")) - (kind in ("r_paren", "r_square"))
        elif kind in ("l_paren", "l_square"):
            depth = 1
            if kind == "l_paren":
                top.append(("group", declaration[index - 1][0] if index else ""))
        elif kind == "template" and index + 1 < count and declaration[index + 1][0] == "less":
            angles = parentheses = 0
            index += 1
            while index < count:
                inner = declaration[index][0]
                parentheses += (inner == "l_paren") - (inner == "r_paren")
                if not parentheses:
                    angles += {"less": 1, "greater": -1, "greatergreater": -2}.get(inner, 0)
                    if angles <= 0:
                        break
                index += 1
            top.append(("template", ""))
        else:
            top.append((kind, declaration[index][1]))
        index += 1
    kinds = [kind for kind, _ in top]
    templated = "template" in kinds
    if "namespace" in kinds or kinds[-2:] == ["extern", "string_literal"]:
        return "namespace", False
    parameters = [i for i, (kind, before) in enumerate(top) if kind == "group" and (
        before in _BEFORE_PARAMETERS or "operator" in kinds[:i])]
    key = next((i for i, kind in enumerate(kinds)
                if kind in ("class", "struct", "union", "enum")), None)
    if key is not None:
        # A class, unless a parameter list follows the key that no name
        # follows: a function that names its return type with the key. (A
        # name behind a group: `struct ALIGNED(8) Name {`, as the text has it
        # where the attribute is a macro.)
        behind = [i for i in parameters if i > key]
        if (kinds[key] == "enum" or not behind or
                kinds[behind[-1] + 1:behind[-1] + 2] == ["identifier"]):
            return ("other" if kinds[key] == "enum" else "class"), templated
    initializer = any(kind == "equal" and kinds[i - 1:i] != ["operator"]
                      for i, kind in enumerate(kinds))
    if not parameters or initializer:
        return "other", templated
    # Behind the `:` of a constructor, `member{...}` is an initializer and
    # not yet the body.
    if "colon" in kinds[parameters[0] + 1:] and kinds[-1] in ("identifier", "greater"):
        return "other", templated
    return "function", templated


def function_bodies(tokens):
    """The bodies of the functions and lambdas that a sequence of tokens
    defines, in the order of their `{`.

    A scan, not a parser: it follows the braces, and at namespace and class
    scope it classifies each `{` by the tokens of the declaration in front
    of it (_kind_of_block). Inside a function body it looks for lambdas only.
    What it cannot classify it takes for something that is not a function,
    so a body it does not know is missed and never invented; a measurement
    checks the other direction (every function llvm-cov has counts for must
    be one the scan found)."""
    bodies = []
    # A frame is (what, its body, the declaration it interrupts, templated).
    stack = []
    declaration = []
    lambda_ = None
    previous = None
    conditionals = []   # the state in front of each #if that is open
    for token in tokens:
        kind = token[0]
        if kind == "#if":
            conditionals.append((list(stack), list(declaration), previous))
            continue
        if kind in ("#else", "#endif"):
            # Every branch of a conditional is read from the state in front
            # of its #if (`#if A  if (x) {  #else  if (y) {  #endif` opens
            # one block), and the text goes on from the end of the last one.
            if not conditionals:
                raise GateError("%s:%d: #%s without #if" % (token[2], token[3], token[1]))
            if kind == "#else":
                stack, declaration, previous = (list(conditionals[-1][0]),
                                                list(conditionals[-1][1]), conditionals[-1][2])
                lambda_ = None
            else:
                conditionals.pop()
            continue
        body_of_lambda = False
        if lambda_ is not None:
            verdict = lambda_.feed(kind)
            body_of_lambda = verdict == "body"
            if verdict == "no":
                lambda_ = None
        elif kind == "l_square" and previous in _BEFORE_A_LAMBDA:
            lambda_ = _Lambda(token)
        at_scope = not stack or stack[-1][0] in ("namespace", "class")
        if kind == "l_brace":
            if body_of_lambda:
                body = Body(token, True, lambda_.introducer)
                bodies.append(body)
                stack.append(("lambda", body, declaration if at_scope else None, True))
                lambda_ = None
            elif at_scope:
                what, templated = _kind_of_block(declaration)
                templated = templated or any(frame[3] for frame in stack)
                body = None
                if what == "function":
                    body = Body(token, templated)
                    bodies.append(body)
                stack.append((what, body, declaration, templated))
                declaration = []
            else:
                stack.append(("block", None, None, False))
        elif kind == "r_brace":
            if not stack:
                raise GateError("%s:%d: a `}` that closes nothing" % (token[2], token[3]))
            what, body, interrupted, _ = stack.pop()
            if body is not None:
                body.end = (token[3], token[4])
            if what in ("function", "namespace"):
                declaration = []
            elif interrupted is not None:
                # `struct X { ... } x;`, `int a[] = {1, 2};`, `X() : a{1} {`:
                # the declaration goes on behind the block.
                declaration = interrupted + [("braces", "{}")]
        elif at_scope:
            if kind == "semi" or (kind == "colon" and len(declaration) == 1 and
                                  declaration[0][0] in ("public", "private", "protected")):
                declaration = []
            else:
                declaration.append((kind, token[1]))
        previous = kind
    if stack:
        raise GateError("the braces do not close: %d blocks are open at the end of the tokens"
                        % len(stack))
    return bodies


# --- llvm-cov's counts --------------------------------------------------------

def line_counts(segments):
    """line -> execution count of every line llvm-cov has code for, from the
    segments of a file: the rule of llvm-cov's own line view
    (LineCoverageStats). `controls` compares the two for every line of a
    measurement, with the llvm-cov at hand."""
    by_line = {}
    for segment in segments:
        by_line.setdefault(segment[0], []).append(segment)
    counts = {}
    if not segments:
        return counts
    wrapped = None
    previous = []
    for line in range(segments[0][0], segments[-1][0] + 1):
        if previous:
            wrapped = previous[-1]
        here = by_line.get(line, [])
        previous = here
        starts = [s for s in here if s[3] and s[4] and not s[5]]
        skipped = bool(here) and not here[0][3] and here[0][4]
        mapped = not skipped and ((wrapped is not None and wrapped[3]) or bool(starts))
        # A line on which a region with a count starts has a count, also
        # behind the start of a skipped region (an `if constexpr`, of which
        # one instantiation compiles one branch and another the other).
        mapped = mapped or any(s[3] and s[4] for s in here)
        if not mapped:
            continue
        count = wrapped[2] if wrapped is not None else 0
        for segment in starts:
            count = max(count, segment[2])
        counts[line] = count
    return counts


def unexecuted_spans(segments, counts, source):
    """Parts of executed lines that are never executed: (line, column, text)."""
    spans = []
    for index, segment in enumerate(segments):
        line, column, count, has_count, _, is_gap = segment[:6]
        if not has_count or count != 0 or is_gap or counts.get(line, 0) == 0:
            continue
        end = len(source.lines[line - 1]) + 1
        if index + 1 < len(segments) and segments[index + 1][0] == line:
            end = segments[index + 1][1]
        text = code_text(source.lines[line - 1][column - 1:end - 1])
        if has_code(text):
            spans.append((line, column, text))
    return spans


def normalize_symbol(name):
    """A demangled function name as the list writes it: without the file
    that a function with internal linkage is prefixed with, without the
    library's namespaces, and with one name for the 64-bit unsigned type."""
    name = re.sub(r"^[^:()<> ]+\.(cpp|h):", "", name)
    name = name.replace("shewchuk::detail::", "").replace("(anonymous namespace)::", "")
    name = name.replace("unsigned long long", "uint64").replace("unsigned long", "uint64")
    return collapse(name)


class Function:
    """One function of the source, with every record llvm-cov has for it:
    one per instantiation of a template, otherwise one, and none for a
    function that the compiler makes no code for."""

    def __init__(self, source, body, start=None, end=None):
        self.file = source.relative
        self.start = start or (body.line, body.column)   # (line, column) of the body
        self.end = end or body.end
        self.templated = body.templated
        self.is_lambda = body.introducer is not None
        # The macro whose definition has the `{`, if a macro writes the body.
        # llvm-cov counts such a function at the lines of the macro, so all
        # the functions that one macro writes are one function here, with a
        # record each, as the instantiations of a template are.
        self.macro = source.macro_at(self.start[0]) if body.spelled else None
        if self.macro:
            self.end = end or (source.macro_range(self.macro)[1], 0)
        # A lambda has no name: its items say "lambda" and, as their
        # "signature", the statement in front of its body
        # (`auto next = [](auto y)`).
        self.declaration = source.declaration(*self.start)
        self.name = "lambda" if self.is_lambda else (
            name_of_declaration(self.declaration) or self.declaration)
        # Another function of the file has the name: the items say which.
        self.ambiguous = self.is_lambda
        self.records = []           # (symbol, count)

    @property
    def executed(self):
        return any(count > 0 for _, count in self.records)

    def context(self):
        if self.macro:
            return {"macro": self.macro}
        context = {"function": self.name}
        if self.ambiguous:
            context["signature"] = self.declaration
        return context


def relative_to(root):
    """A function that makes a file name the name the items use: relative to
    the repository, with `/`; None for a file outside it."""
    prefix = os.path.join(os.path.realpath(root), "")
    known = {}

    def relative_of(filename, directory=None):
        key = (directory, filename)
        if key not in known:
            path = os.path.realpath(os.path.join(directory or root, filename))
            known[key] = (path[len(prefix):].replace(os.sep, "/")
                          if path.startswith(prefix) else None)
        return known[key]
    return relative_of


class Measurement:
    """What one `llvm-cov export` says about the gated sources, and what the
    function bodies of the translation units (function_bodies(), of the
    tokens clang reads) say that llvm-cov cannot: which functions the
    compiler made no code for."""

    def __init__(self, export, root, bodies, demangle=None):
        data = export["data"][0]
        self.root = root
        self.sources = {}
        self.summary = {}
        self.counts = {}
        self.segments = {}
        self.reported_only = {}
        relative_of = relative_to(root)
        self._relative = {}
        for entry in data["files"]:
            relative = relative_of(entry["filename"])
            if relative is None:
                continue
            self._relative[entry["filename"]] = relative
            if not relative.startswith(GATED_PREFIX):
                self.reported_only[relative] = entry["summary"]
                continue
            self.sources[relative] = Source(root, relative)
            self.summary[relative] = entry["summary"]
            self.segments[relative] = entry["segments"]
            self.counts[relative] = line_counts(entry["segments"])

        # The bodies by the place of their `{`: where it is expanded and,
        # for a body that a macro writes, where it is spelled (llvm-cov names
        # such a function by either).
        by_place = {}
        for body in bodies:
            for place in ((body.file, body.line, body.column), body.spelled):
                if place and place[0]:
                    by_place.setdefault(tuple(place), []).append(body)
        for place in by_place:
            if place[0].startswith(GATED_PREFIX) and place[0] not in self.sources:
                # A file in which the compiler made code for nothing.
                self.sources[place[0]] = Source(root, place[0])
                self.segments[place[0]] = []
                self.counts[place[0]] = {}

        symbols = [function["name"] for function in data["functions"]]
        demangled = demangle(symbols) if demangle else symbols
        self.functions = {}
        self.records_of = {}    # the key of a function -> its records in the export
        self._records = []      # (symbol, count, [(branch, true, false)])
        branches = {}
        with_record = set()
        not_found = []
        for function, symbol in zip(data["functions"], demangled):
            filenames = [self._relative.get(name) for name in function["filenames"]]
            # The regions of a record that are code, in the order of the
            # source. The body is the first of them that starts at the `{`
            # of a body of the scan: the first one, except in a constructor,
            # where the initializers of the members come before it.
            code = [region for region in function["regions"] if region[7] == 0]
            if not code or filenames[code[0][5]] not in self.sources:
                continue
            body = next((region for region in code
                         if (filenames[region[5]], region[0], region[1]) in by_place), None)
            if body is None:
                not_found.append("%s:%d:%d (%s)" % (
                    filenames[code[0][5]], code[0][0], code[0][1], normalize_symbol(symbol)))
                continue
            relative = filenames[body[5]]
            key = (relative, body[0], body[1])
            found = by_place[key]
            with_record.update(id(one) for one in found)
            if key not in self.functions:
                self.functions[key] = Function(self.sources[relative], found[0],
                                               (body[0], body[1]), (body[2], body[3]))
            self.functions[key].records.append((normalize_symbol(symbol), function["count"]))
            self.records_of.setdefault(key, []).append(function)
            own = []
            for branch in function.get("branches", []):
                where = filenames[branch[6]]
                if where not in self.sources or branch[8] != 4:
                    continue
                place = (where,) + tuple(branch[:4])
                total = branches.setdefault(place, [0, 0])
                total[0] += branch[4]
                total[1] += branch[5]
                own.append((place, branch[4], branch[5]))
            self._records.append((normalize_symbol(symbol), function["count"], own))
        self.branches = branches
        if not_found:
            # Then a body without a record could be missed in the same way,
            # and "everything else is executed" would not be known.
            raise GateError(
                "llvm-cov has counts for %d functions whose body the scan of the tokens did "
                "not find: %s. function_bodies() in tools/coverage_gate.py does not know the "
                "form of their declaration and has to learn it."
                % (len(not_found), "; ".join(not_found[:8])))
        # The bodies that llvm-cov has no record for: the compiler made no
        # code for them. (One that a macro writes is where the macro is.)
        for body in bodies:
            key = tuple(body.spelled if body.spelled and body.spelled[0] else
                        (body.file, body.line, body.column))
            if (id(body) not in with_record and key[0] in self.sources and
                    key not in self.functions):
                self.functions[key] = Function(self.sources[key[0]], body, key[1:])
        by_name = {}
        for function in self.functions.values():
            if not function.macro:
                by_name.setdefault((function.file, function.name), []).append(function)
        for same in by_name.values():
            if len(same) > 1:
                for function in same:
                    function.ambiguous = True
        self._by_file = {}
        for function in self.functions.values():
            self._by_file.setdefault(function.file, []).append(function)

    def function_at(self, relative, line):
        """The innermost function whose body has this line."""
        best = None
        for function in self._by_file.get(relative, []):
            if function.start[0] <= line <= function.end[0]:
                if best is None or function.start[0] >= best.start[0]:
                    best = function
        return best

    def context_at(self, relative, line):
        """(context, first line, last line) of what a line belongs to: its
        function, else its macro, else the file."""
        function = self.function_at(relative, line)
        if function is not None:
            return function.context(), function.start[0], function.end[0], function
        source = self.sources[relative]
        macro = source.macro_at(line)
        if macro:
            first, last = source.macro_range(macro)
            return {"macro": macro}, first, last, None
        return {}, 1, len(source.lines), None

    def items(self):
        """Every item of the measurement, each with the line it is on."""
        found = []
        unexecuted_functions = set()
        for key in sorted(self.functions):
            function = self.functions[key]
            if not function.executed:
                unexecuted_functions.add(key)
                item = {"file": function.file}
                item.update(function.context())
                item["not_called" if function.records else "not_compiled"] = True
                found.append((item, function.start[0]))
                continue
            for symbol, count in sorted(set(function.records)):
                if count == 0 and not any(c > 0 for s, c in function.records if s == symbol):
                    item = {"file": function.file}
                    item.update(function.context())
                    item["instantiation"] = symbol
                    found.append((item, function.start[0]))

        def in_unexecuted_function(relative, line):
            function = self.function_at(relative, line)
            return (function is not None and
                    (function.file,) + function.start in unexecuted_functions)

        for relative in sorted(self.sources):
            source = self.sources[relative]
            counts = self.counts[relative]
            # Runs of lines with code that are never executed. A line without
            # code does not end a run; any other line does (one that is
            # executed, and one the compiler has no code for, a preprocessor
            # directive say), and so does the end of the function.
            never = [line for line in sorted(counts)
                     if counts[line] == 0 and has_code(source.text(line)) and
                     not in_unexecuted_function(relative, line)]
            run = []
            run_context = None
            for line in never + [None]:
                context = self.context_at(relative, line)[:3] if line is not None else None
                extends = (line is not None and run and context == run_context and
                           not any(has_code(source.text(between))
                                   for between in range(run[-1] + 1, line)))
                if run and not extends:
                    item = {"file": relative}
                    item.update(run_context[0])
                    item["lines"] = [source.text(number) for number in run]
                    found.append((item, run[0]))
                    run = []
                if line is not None:
                    if not run:
                        run_context = context
                    run.append(line)

            # Branch outcomes that never occur, of conditions that are
            # evaluated.
            branch_lines = set()
            for (where, line1, column1, line2, column2), (true, false) in sorted(
                    self.branches.items()):
                if where != relative or true + false == 0 or (true > 0 and false > 0):
                    continue
                if in_unexecuted_function(relative, line1):
                    continue
                item = {"file": relative}
                item.update(self.context_at(relative, line1)[0])
                item["branch"] = source.span(line1, column1, line2, column2)
                item["never"] = "true" if true == 0 else "false"
                found.append((item, line1))
                branch_lines.update(range(line1, line2 + 1))

            # Parts of executed lines that are never executed and that no
            # branch of the line accounts for.
            for line, _, text in unexecuted_spans(self.segments[relative], counts, source):
                if line in branch_lines or in_unexecuted_function(relative, line):
                    continue
                item = {"file": relative}
                item.update(self.context_at(relative, line)[0])
                item["region"] = text
                item["on"] = source.text(line)
                found.append((item, line))

        return self._with_occurrences(found)

    def _with_occurrences(self, found):
        """Adds "occurrence" to the items whose text stands more than once in
        their function or macro."""
        numbered = []
        seen = {}
        for item, line in sorted(found, key=lambda pair: (pair[0]["file"], pair[1])):
            if "lines" in item:
                source = self.sources[item["file"]]
                _, first, last, _ = self.context_at(item["file"], line)
                places = places_of_lines(source, item["lines"], first, last)
                if line not in places:
                    # The run is consecutive lines with code of one function,
                    # so the search of the text finds it where it is.
                    raise GateError("%s:%d: the lines that are not executed are not found "
                                    "again by their text: %r" % (item["file"], line,
                                                                 item["lines"]))
                if len(places) > 1:
                    item["occurrence"] = places.index(line) + 1
            elif "branch" in item or "region" in item:
                # Numbered among the items of the same text, by position: the
                # conditions themselves come from the compiler, not from a
                # search of the text.
                key = item_key(item)
                seen[key] = seen.get(key, 0) + 1
                if seen[key] > 1:
                    item["occurrence"] = seen[key]
            numbered.append((item, line))
        return numbered

    def partly_executed(self):
        """Outcomes of conditions that one instantiation of a template, or one
        function that expands a macro, never has while another has them.
        These are not items: the gate counts an outcome as taken if any
        instantiation or expansion takes it."""
        found = set()
        for symbol, count, own in self._records:
            if count == 0:
                continue
            for place, true, false in own:
                total = self.branches[place]
                text = self.sources[place[0]].span(*place[1:])
                if true + false == 0:
                    if total[0] + total[1]:
                        found.add((place[0], place[1], text, "evaluated", symbol))
                    continue
                if true == 0 and total[0]:
                    found.add((place[0], place[1], text, "true", symbol))
                if false == 0 and total[1]:
                    found.add((place[0], place[1], text, "false", symbol))
        return [{"file": file, "line": line, "condition": text, "never": never, "in": symbol}
                for file, line, text, never, symbol in sorted(found)]

    def instantiations(self):
        """Per function with more than one record: how many run."""
        result = []
        for key in sorted(self.functions):
            function = self.functions[key]
            symbols = sorted(set(symbol for symbol, _ in function.records))
            if len(symbols) < 2:
                continue
            run = [s for s in symbols
                   if any(count > 0 for symbol, count in function.records if symbol == s)]
            result.append({"file": function.file, "function": function.name,
                           "line": function.start[0], "instantiations": len(symbols),
                           "executed": len(run),
                           "never_executed": [s for s in symbols if s not in run]})
        return result

    def places(self, item):
        """The places of attribute() that a list item is about."""
        line, _ = self.locate(item)
        if line is None:
            return []
        relative = item["file"]
        if item.get("not_called") or item.get("not_compiled") or "instantiation" in item:
            function = self.function_at(relative, line)
            return [(relative, function.start[0], symbol) for symbol, _ in function.records
                    if "instantiation" not in item or symbol == item["instantiation"]]
        if "lines" in item:
            return [(relative, number)
                    for number in lines_of_run(self.sources[relative], item["lines"], line)]
        if "branch" in item:
            source = self.sources[relative]
            _, first, last, _ = self.context_at(relative, line)
            return [(relative, line1, column1, item["never"])
                    for (where, line1, column1, line2, column2) in self.branches
                    if where == relative and first <= line1 <= last and
                    source.span(line1, column1, line2, column2) == item["branch"]]
        return [(relative, line)]

    def locate(self, item):
        """Where the measurement finds what a list item names, and what it
        says about it: (line or None, description)."""
        relative = item.get("file")
        if relative not in self.sources:
            return None, "the measurement has no code in %s" % relative
        source = self.sources[relative]
        if "macro" in item:
            macro = source.macro_range(item["macro"])
            if macro is None:
                return None, "%s has no macro %s" % (relative, item["macro"])
            first, last = macro
            function = None
            if kind_of(item) in ("not_compiled", "not_called", "instantiation"):
                written = [f for f in self._by_file.get(relative, [])
                           if f.macro == item["macro"]]
                if len(written) != 1:
                    return None, "the macro %s writes the bodies of %d functions" % (
                        item["macro"], len(written))
                function = written[0]
        elif "function" in item:
            functions = [f for f in self._by_file.get(relative, [])
                         if f.name == item["function"] and
                         ("signature" not in item or f.declaration == item["signature"])]
            if not functions:
                return None, "%s has no function %s" % (relative, describe_context(item))
            if len(functions) > 1:
                return None, ("%s has %d functions %s: the entry needs \"signature\", one of %s"
                              % (relative, len(functions), item["function"],
                                 "; ".join(json.dumps(f.declaration) for f in functions)))
            function = functions[0]
            first, last = function.start[0], function.end[0]
        else:
            first, last = 1, len(source.lines)
            function = None
        if item.get("not_called") or item.get("not_compiled"):
            if not function.records:
                return first, "the compiler makes no code for it"
            if not function.executed:
                return first, "the compiler makes code for it, and it is not entered"
            return first, ("it is entered (%s)" % ", ".join(
                "%s: %d times" % (symbol, count) for symbol, count in function.records
                if count > 0))[:400]
        if "instantiation" in item:
            counts = [count for symbol, count in function.records
                      if symbol == item["instantiation"]]
            if not counts:
                return first, "the object code has no such instantiation; it has %s" % "; ".join(
                    sorted(set(symbol for symbol, _ in function.records)))[:1500]
            return first, ("it is entered %d times" % max(counts) if max(counts)
                           else "it is not entered")
        if "lines" in item:
            places = places_of_lines(source, item["lines"], first, last)
            wanted = item.get("occurrence", 1)
            if not places:
                return None, "these lines are not in %s" % describe_context(item)
            if len(places) > 1 and "occurrence" not in item:
                return None, ("these lines stand %d times in %s (lines %s): the entry needs "
                              "\"occurrence\"" % (len(places), describe_context(item),
                                                  ", ".join(map(str, places))))
            if wanted < 1 or wanted > len(places):
                return None, "these lines stand %d times in %s, not %d" % (
                    len(places), describe_context(item), wanted)
            line = places[wanted - 1]
            counts = self.counts[relative]
            numbers = lines_of_run(source, item["lines"], line)
            executed = [(n, counts[n]) for n in numbers if counts.get(n, 0) > 0]
            if executed:
                return line, "executed: " + ", ".join(
                    "line %d %d times" % pair for pair in executed)
            return line, "not executed, but not a run of its own in the measurement"
        if "branch" in item:
            # (An occurrence numbers the conditions of this text that have an
            # outcome that never occurs: what is said here is what every
            # condition of this text does.)
            matches = []
            for (where, line1, column1, line2, column2), (true, false) in sorted(
                    self.branches.items()):
                if (where == relative and first <= line1 <= last and
                        source.span(line1, column1, line2, column2) == item["branch"]):
                    matches.append((line1, true, false))
            if not matches:
                return None, "no condition with this text in %s" % describe_context(item)
            return matches[0][0], "; ".join(
                "line %d: true %d times, false %d times" % match for match in matches)
        if "region" in item:
            for line in range(first, last + 1):
                if source.text(line) == item.get("on"):
                    return line, "line %d is executed %d times" % (
                        line, self.counts[relative].get(line, 0))
            return None, "no such line in %s" % describe_context(item)
        return None, "not an item"


def places_of_lines(source, texts, first, last):
    """The lines of [first, last] at which the run `texts` starts: the lines
    with code from there on are these texts, in this order."""
    places = []
    for line in range(first, last + 1):
        if source.text(line) == texts[0] and lines_of_run(source, texts, line, last) is not None:
            places.append(line)
    return places


def lines_of_run(source, texts, line, last=None):
    """The line numbers of the run `texts` that starts at `line`, or None."""
    last = len(source.texts) if last is None else last
    numbers = []
    for text in texts:
        while line <= last and not has_code(source.text(line)):
            line += 1
        if line > last or source.text(line) != text:
            return None
        numbers.append(line)
        line += 1
    return numbers


# --- The list ----------------------------------------------------------------

def describe_context(item):
    if "macro" in item:
        return "the macro %s" % item["macro"]
    if "function" in item:
        return "%s()" % item["function"] + (
            " [%s]" % item["signature"] if "signature" in item else "")
    return "the file"


# The kinds of item, by the key that an item of the kind has.
ITEM_KINDS = ("not_compiled", "not_called", "instantiation", "lines", "branch", "region")


def kind_of(item):
    return next(kind for kind in ITEM_KINDS if kind in item)


def item_key(item):
    """What makes two items the same item."""
    if item.get("not_compiled"):
        kind = ("not_compiled",)
    elif item.get("not_called"):
        kind = ("not_called",)
    elif "instantiation" in item:
        kind = ("instantiation", item["instantiation"])
    elif "lines" in item:
        kind = ("lines", tuple(item["lines"]))
    elif "branch" in item:
        kind = ("branch", item["branch"], item.get("never"))
    elif "region" in item:
        kind = ("region", item["region"], item.get("on"))
    else:
        kind = ("?", json.dumps(item, sort_keys=True))
    return (item.get("file"), item.get("function"), item.get("signature"), item.get("macro"),
            item.get("occurrence", 1)) + kind


def describe_item(item):
    where = "%s, %s" % (item.get("file"), describe_context(item))
    if "macro" in item and kind_of(item) in ("not_compiled", "not_called", "instantiation"):
        where = "%s, the functions that the macro %s writes" % (item.get("file"), item["macro"])
    if item.get("not_compiled"):
        return ("%s: no code: the compiler makes none for it (nothing uses this template or "
                "lambda), so it has no counters" % where)
    if item.get("not_called"):
        return "%s: never called" % where
    if "instantiation" in item:
        return "%s: the instantiation %s is never called" % (where, item["instantiation"])
    occurrence = " (occurrence %d)" % item["occurrence"] if "occurrence" in item else ""
    if "lines" in item:
        return "%s: never executed%s:\n%s" % (
            where, occurrence, "\n".join("        " + text for text in item["lines"]))
    if "branch" in item:
        return "%s: the condition `%s` is never %s%s" % (
            where, item["branch"], item.get("never"), occurrence)
    if "region" in item:
        return "%s: `%s` is never executed%s, on the line\n        %s" % (
            where, item["region"], occurrence, item.get("on"))
    return "%s: %s" % (where, json.dumps(item))


def shown(path):
    """A path as the messages print it: relative to the repository if it is
    inside it."""
    relative = os.path.relpath(os.path.abspath(path), ROOT)
    return path if relative.startswith("..") else relative.replace(os.sep, "/")


class ListError(Exception):
    """The list is not a file that can be read: exit status 1, as for a
    list that is read and is not well formed."""


def load_list(path):
    try:
        with open(path, encoding="utf-8") as handle:
            return json.load(handle)
    except (OSError, ValueError) as error:
        raise ListError("%s cannot be read as the list: %s" % (shown(path), error))


def check_list(document):
    """The errors of the list's own form; nothing is compared with a source
    or a measurement."""
    errors = []
    if not isinstance(document, dict) or not isinstance(document.get("entries"), list):
        return ["the list is not an object with \"entries\""]
    unknown = set(document) - {"note", "excluded_tests", "entries"}
    if unknown:
        errors.append("unknown keys of the list: %s" % ", ".join(sorted(unknown)))
    seen_ids = set()
    seen_items = {}
    for number, entry in enumerate(document["entries"], 1):
        name = "entry %d" % number
        if not isinstance(entry, dict):
            errors.append("%s is not an object" % name)
            continue
        if isinstance(entry.get("id"), str) and entry["id"]:
            name = "entry %s" % entry["id"]
            if entry["id"] in seen_ids:
                errors.append("%s: the id is used twice" % name)
            seen_ids.add(entry["id"])
        else:
            errors.append("%s has no \"id\"" % name)
        unknown = set(entry) - {"id", "category", "reason", "platforms", "items"}
        if unknown:
            errors.append("%s: unknown keys %s" % (name, ", ".join(sorted(unknown))))
        if entry.get("category") not in CATEGORIES:
            errors.append("%s: the category %s is not one of %s (an entry that --update wrote "
                          "has none yet: say why the code is not executed)"
                          % (name, json.dumps(entry.get("category")), ", ".join(CATEGORIES)))
        reason = entry.get("reason")
        if not isinstance(reason, str) or len(reason.split()) < 5:
            errors.append("%s has no reason (a sentence a reader can check)" % name)
        platforms = entry.get("platforms")
        if platforms is not None and (
                not isinstance(platforms, list) or not platforms or
                any(platform not in PLATFORMS for platform in platforms)):
            errors.append("%s: \"platforms\" is not a list of %s" % (name, ", ".join(PLATFORMS)))
        items = entry.get("items")
        if not isinstance(items, list) or not items:
            errors.append("%s has no items" % name)
            continue
        for item in items:
            problem = check_item(item)
            if problem:
                errors.append("%s: %s: %s" % (name, problem, json.dumps(item)))
                continue
            for platform in platforms or PLATFORMS:
                key = (platform,) + item_key(item)
                if key in seen_items:
                    errors.append("%s names an item that %s names too: %s"
                                  % (name, seen_items[key], describe_item(item)))
                seen_items[key] = name
    excluded = document.get("excluded_tests", [])
    if not isinstance(excluded, list):
        errors.append("\"excluded_tests\" is not a list")
    else:
        for entry in excluded:
            if (not isinstance(entry, dict) or not isinstance(entry.get("test"), str) or
                    not isinstance(entry.get("reason"), str) or
                    len(entry["reason"].split()) < 5):
                errors.append("an excluded test needs \"test\" and a \"reason\": %s"
                              % json.dumps(entry))
    return errors


def check_item(item):
    if not isinstance(item, dict) or not isinstance(item.get("file"), str):
        return "an item needs a \"file\""
    kinds = [key for key in ITEM_KINDS if key in item]
    if len(kinds) != 1:
        return "an item is one of %s" % ", ".join(ITEM_KINDS)
    allowed = {"file", "function", "signature", "macro", kinds[0]}
    if kinds[0] in ("lines", "branch", "region"):
        allowed.add("occurrence")
    if kinds[0] == "branch":
        allowed.add("never")
        if item.get("never") not in ("true", "false"):
            return "a branch item says \"never\": \"true\" or \"false\""
    if kinds[0] == "region":
        allowed.add("on")
        if not isinstance(item.get("on"), str):
            return "a region item names the line it is \"on\""
    if set(item) - allowed:
        return "unknown keys %s" % ", ".join(sorted(set(item) - allowed))
    if "function" in item and "macro" in item:
        return "an item is in a function or in a macro"
    if (kinds[0] in ("not_compiled", "not_called", "instantiation") and
            "function" not in item and "macro" not in item):
        return "this item needs a \"function\", or the \"macro\" that writes the function"
    if kinds[0] in ("not_compiled", "not_called") and item[kinds[0]] is not True:
        return "\"%s\" is true" % kinds[0]
    if kinds[0] == "lines" and (
            not isinstance(item["lines"], list) or not item["lines"] or
            any(not isinstance(text, str) or not has_code(text) or text != collapse(text)
                for text in item["lines"])):
        return "\"lines\" is a list of source lines with code, white space collapsed"
    if kinds[0] in ("instantiation", "branch", "region") and (
            not isinstance(item[kinds[0]], str) or not item[kinds[0]]):
        return "\"%s\" is a text" % kinds[0]
    if "occurrence" in item and (not isinstance(item["occurrence"], int) or
                                 item["occurrence"] < 1):
        return "\"occurrence\" is a number from 1"
    return None


def check_against_sources(document, root):
    """What `verify` checks without a compiler: every item names text that
    its function, or its macro, has in the source file. (Whether that text is
    executed is what `run` measures.)"""
    errors = []
    sources = {}
    for entry in document.get("entries", []):
        if not isinstance(entry, dict):
            continue
        for item in entry.get("items", []) if isinstance(entry.get("items"), list) else []:
            if check_item(item):
                continue
            relative = item["file"]
            if not relative.startswith(GATED_PREFIX) or ".." in relative.split("/"):
                errors.append("entry %s: %s is not a source of the library (%s...)"
                              % (entry.get("id"), relative, GATED_PREFIX))
                continue
            if relative not in sources:
                try:
                    sources[relative] = Source(root, relative)
                except OSError:
                    sources[relative] = None
            source = sources[relative]
            if source is None:
                errors.append("entry %s: there is no file %s" % (entry.get("id"), relative))
                continue
            try:
                problem = missing_in_source(item, source, entry.get("category"))
            except GateError as error:
                problem = "the text of %s cannot be read: %s" % (relative, error)
            if problem:
                errors.append("entry %s: %s\n    %s" % (
                    entry.get("id"), problem, describe_item(item).replace("\n", "\n    ")))
    return errors


def missing_in_source(item, source, category=None):
    """Why the text of the source does not have what an item names, or None.

    The text of an item is looked for where the item says it is: in the
    macro, or between the braces of the function of that name (of that
    declaration, if the item has a "signature"). Not in the rest of the
    file: the same line can stand in another function. Without a compiler a
    file can have the function more than once (in two branches of an #if);
    then one of them has to have the text."""
    relative = source.relative
    functions = []
    if "macro" in item:
        macro = source.macro_range(item["macro"])
        if macro is None:
            return "%s defines no macro %s" % (relative, item["macro"])
        ranges = [macro]
    elif "function" in item:
        named = [f for f in source.functions() if f.name == item["function"]]
        functions = [f for f in named
                     if "signature" not in item or f.declaration == item["signature"]]
        if not named:
            return "%s has no function %s" % (relative, item["function"])
        if not functions:
            return "%s has no function %s with this declaration; it has %s" % (
                relative, item["function"],
                "; ".join(sorted(set(json.dumps(f.declaration) for f in named))))
        ranges = [(f.start[0], f.end[0]) for f in functions]
    else:
        ranges = [(1, len(source.lines))]
    where = ("%s of %s" % (describe_context(item), relative)
             if "macro" in item or "function" in item else relative)
    if "lines" in item:
        places = max(len(places_of_lines(source, item["lines"], first, last))
                     for first, last in ranges)
        if not places:
            return "%s has no such lines, one behind the other" % where
        if places < item.get("occurrence", 1):
            return "these lines stand %d times in %s; the entry means occurrence %d" % (
                places, where, item.get("occurrence", 1))
    if "branch" in item and not any(item["branch"] in source.text_between(first, last)
                                    for first, last in ranges):
        return "%s has no text `%s`" % (where, item["branch"])
    if "region" in item and not any(item["on"] in source.texts[first - 1:last]
                                    for first, last in ranges):
        return "%s has no line `%s`" % (where, item["on"])
    if item.get("not_compiled") and "function" in item and not any(
            f.templated for f in functions):
        return ("%s is not a template, not a member of a class template and not a lambda: "
                "the compiler makes code for it, and the item is \"not_called\"" % where)
    if category == "compile-time":
        # What can be checked of that reason without a compiler: the item is
        # a function, and the function is constexpr.
        if not item.get("not_called"):
            return "an item of the category compile-time is a function that is never called"
        declarations = ([f.declaration for f in functions] if "function" in item else
                        [source.text_between(*ranges[0])])
        if not any(re.search(r"\bconstexpr\b", declaration) for declaration in declarations):
            return "the category is compile-time, and %s is not constexpr" % where
    return None


def compare(document, measured, platform):
    """The two differences between the list and a measurement.

    Returns (unlisted, stale): items of the measurement that no entry of the
    platform names, as (item, line); and (entry, item) pairs of the list that
    the measurement does not have."""
    listed = {}
    for entry in document["entries"]:
        if platform not in (entry.get("platforms") or PLATFORMS):
            continue
        for item in entry["items"]:
            listed[item_key(item)] = (entry, item)
    found = {item_key(item): (item, line) for item, line in measured}
    unlisted = [found[key] for key in found if key not in listed]
    stale = [listed[key] for key in listed if key not in found]
    unlisted.sort(key=lambda pair: (pair[0]["file"], pair[1]))
    return unlisted, stale


def updated_list(document, measured, platform, locate):
    """The list as `--update` writes it: without what the measurement does
    not have, and with a new entry, without category and reason, for what it
    has and the list does not."""
    result = copy.deepcopy(document)
    unlisted, stale = compare(document, measured, platform)
    stale_keys = {(id(entry), item_key(item)) for entry, item in stale}
    entries = []
    for original, entry in zip(document["entries"], result["entries"]):
        applies = platform in (original.get("platforms") or PLATFORMS)
        kept = [item for item in entry["items"]
                if not applies or (id(original), item_key(item)) not in stale_keys]
        if len(kept) == len(entry["items"]):
            entries.append(entry)
        elif original.get("platforms") and len(original["platforms"]) > 1 and any(
                locate(item)[0] is not None for item in original["items"]
                if (id(original), item_key(item)) in stale_keys):
            # Still in the source and executed here: the other platforms keep it.
            entry["platforms"] = [p for p in original["platforms"] if p != platform]
            entries.append(entry)
        elif kept:
            entry["items"] = kept
            entries.append(entry)
    used = {entry.get("id") for entry in entries}
    for item, line in unlisted:
        base = "new.%s.%s" % (os.path.basename(item["file"]).split(".")[0],
                              item.get("function") or item.get("macro") or "file")
        name, number = base, 1
        while name in used:
            number += 1
            name = "%s.%d" % (base, number)
        used.add(name)
        entries.append({"id": name, "category": "", "reason": "", "items": [item]})
    result["entries"] = entries
    return result


def format_list(document):
    """The list as text: one line per item, so that a change of the list is a
    change of the lines it is about."""
    def text(value):
        return json.dumps(value, ensure_ascii=False)

    lines = ["{"]
    if "note" in document:
        lines.append("  \"note\": %s," % text(document["note"]))
    lines.append("  \"excluded_tests\": [")
    excluded = document.get("excluded_tests", [])
    for number, entry in enumerate(excluded):
        lines.append("    %s%s" % (text(entry), "," if number + 1 < len(excluded) else ""))
    lines.append("  ],")
    lines.append("  \"entries\": [")
    entries = document["entries"]
    for number, entry in enumerate(entries):
        lines.append("    {")
        for key in ("id", "category", "platforms", "reason"):
            if key in entry:
                lines.append("      %s: %s," % (text(key), text(entry[key])))
        lines.append("      \"items\": [")
        items = entry.get("items", [])
        for index, item in enumerate(items):
            lines.append("        %s%s" % (text(item), "," if index + 1 < len(items) else ""))
        lines.append("      ]")
        lines.append("    }%s" % ("," if number + 1 < len(entries) else ""))
    lines.append("  ]")
    lines.append("}")
    return "\n".join(lines) + "\n"


def write_list(document, path):
    with open(path, "w", encoding="utf-8") as handle:
        handle.write(format_list(document))


# --- The tree, the tests, the tools ------------------------------------------

def tool(command, what, cwd=None, text_in=None, silent=True):
    """Runs a tool that the measurement depends on and returns the finished
    process. A tool that cannot be run, that fails, or (silent) that writes
    a warning is a failure of the tooling, not a finding about the tests:
    GateError, exit status 2. Nothing a tool says is dropped: llvm-cov
    answers a profile that does not belong to the objects with exit status 0,
    a warning, and counts without the functions that changed."""
    try:
        process = subprocess.run(command, capture_output=True, text=True, errors="replace",
                                 cwd=cwd, input=text_in)
    except OSError as error:
        raise GateError("%s: %s cannot be run: %s" % (what, command[0], error))
    said = process.stderr.strip()
    if process.returncode != 0:
        raise GateError("%s: %s failed with exit status %d%s" % (
            what, os.path.basename(command[0]), process.returncode,
            ":\n" + (said or process.stdout.strip())[-2000:] if said or process.stdout else ""))
    if silent and said:
        hint = ""
        if "mismatched data" in said or "out of date" in said:
            hint = ("\nThe profiles are not those of these objects: they were built again "
                    "after the tests ran. Run the tests again (without --reuse).")
        raise GateError("%s: %s warns:\n%s%s" % (what, os.path.basename(command[0]),
                                                  said[-2000:], hint))
    return process


def objects_identity(tree):
    """What the objects of the library are: a hash of each."""
    identity = {}
    for path in tree["objects"]:
        with open(path, "rb") as handle:
            identity[path] = hashlib.sha256(handle.read()).hexdigest()
    return identity


def require_objects_of_the_run(tree, work):
    """The profiles of a run say something about the objects that the tests
    of that run executed, and about no others. llvm-cov does not hold that.
    Given the profile of another build it exits with status 0 and leaves a
    function that changed out with a warning (LLVM 22), or counts it as
    never called with no warning at all (seen with LLVM 20.1 and with Apple
    clang 21 for one of three edits tried, when the object was older than
    the profile). So the run records its objects, and what reads its
    profiles later (--reuse, `controls`) requires the same ones."""
    path = os.path.join(work, "objects.json")
    if not os.path.isfile(path):
        raise GateError("%s has no record of a whole run: run the tests (without --reuse)"
                        % work)
    with open(path, encoding="utf-8") as handle:
        recorded = json.load(handle)
    if recorded != objects_identity(tree):
        raise GateError(
            "the objects of the library are not the ones that the tests of the last run "
            "executed: the tree was built again since. The profiles of that run say nothing "
            "about this code. Run the tests again (without --reuse).")


def load_tree(build):
    path = os.path.join(build, TREE_FILE)
    if not os.path.isfile(path):
        raise GateError(
            "%s is not a coverage tree (no %s): configure one with -DSHEWCHUK_COVERAGE=ON, "
            "LLVM's clang and -DSHEWCHUK_BUILD_BENCH=OFF, and build it" % (build, TREE_FILE))
    with open(path, encoding="utf-8") as handle:
        tree = json.load(handle)
    for key in ("llvm_cov", "llvm_profdata"):
        if not tree.get(key) or not os.path.isfile(tree[key]):
            raise GateError("the coverage tree names no %s that exists (%r)" % (key, tree.get(key)))
    for path in tree["objects"]:
        if not os.path.isfile(path):
            raise GateError("the object %s does not exist: build the tree" % path)
    tree["build"] = build
    return tree


def platform_of(tree):
    system = {"Linux": "linux", "Darwin": "macos", "Windows": "windows"}.get(
        tree["system_name"], tree["system_name"].lower())
    processor = tree["system_processor"].lower()
    processor = {"amd64": "x86_64", "aarch64": "arm64"}.get(processor, processor)
    return "%s-%s" % (system, processor)


def require_recorded_platform(platform):
    """The list says what is not executed on the platforms it was recorded
    on. On any other one no entry holds, every item of the measurement would
    come out as "not on the list", and --update would write them all down
    without a reason."""
    if platform not in PLATFORMS:
        raise GateError(
            "the list has not been recorded for the platform %s (it has: %s). --report-only "
            "measures without comparing. To record the platform, add it to PLATFORMS in "
            "tools/coverage_gate.py, run with --update and give every entry that does not "
            "hold everywhere its \"platforms\"." % (platform, ", ".join(PLATFORMS)))


def list_tests(tree, build):
    output = tool([tree["ctest"], "--test-dir", build, "--show-only=json-v1"],
                  "the list of the tests", silent=False).stdout
    return [test["name"] for test in json.loads(output)["tests"]]


def bodies_of_tree(tree):
    """The function bodies of the library's translation units as the tree's
    compiler reads them: function_bodies() of the tokens that clang prints
    for the compile command of each object (-Xclang -dump-tokens: the
    preprocessor's output, so what an #if leaves out is not there, and what
    a macro writes is). The result is kept in the tree."""
    if "bodies" in tree:
        return tree["bodies"]
    path = os.path.join(tree["build"], "compile_commands.json")
    if not os.path.isfile(path):
        raise GateError("%s does not exist: the coverage tree has to be configured again "
                        "(tests/coverage/CMakeLists.txt asks CMake for the compile commands "
                        "of the library, which the Ninja and Makefile generators write)" % path)
    with open(path, encoding="utf-8") as handle:
        commands = json.load(handle)
    objects = {os.path.realpath(path) for path in tree["objects"]}
    relative_of = relative_to(tree["source_dir"])
    bodies = {}
    for entry in commands:
        arguments = entry.get("arguments") or shlex.split(entry["command"])
        directory = entry["directory"]
        if "-o" not in arguments[:-1]:
            continue
        output = os.path.realpath(
            os.path.join(directory, arguments[arguments.index("-o") + 1]))
        if output not in objects:
            continue
        objects.remove(output)
        command = []
        skip = False
        for argument in arguments:
            if skip or argument in ("-c", "-MD", "-MMD", "-MP"):
                skip = False
            elif argument in ("-o", "-MT", "-MF", "-MQ"):
                skip = True
            else:
                command.append(argument)
        process = tool(command + ["-fsyntax-only", "-Xclang", "-dump-tokens"],
                       "the tokens of %s" % os.path.basename(entry["file"]), cwd=directory,
                       silent=False)
        tokens = tokens_of_dump(process.stderr,
                                lambda name, directory=directory: relative_of(name, directory))
        if not any(token[2] for token in tokens):
            raise GateError("the tokens of %s: clang printed no token of a file of the "
                            "repository:\n%s" % (entry["file"], process.stderr[-1000:]))
        for body in function_bodies(tokens):
            if body.file:
                bodies.setdefault((body.file, body.line, body.column, body.spelled), body)
    if objects:
        raise GateError("%s has no compile command for %s" % (path, ", ".join(sorted(objects))))
    tree["bodies"] = list(bodies.values())
    return tree["bodies"]


_STATUS = re.compile(r"Test\s+#\d+:\s+\S+\s+\.+\s*(.*?)\s+[0-9.]+ sec")


def run_test(tree, build, index, name, directory):
    """One test, by one ctest process, with a profile directory of its own."""
    os.makedirs(directory, exist_ok=True)
    environment = dict(os.environ)
    # %m: one file per instrumented binary, into which every process of the
    # test merges its counts (a second process of one binary adds to the
    # file; it does not replace it).
    environment["LLVM_PROFILE_FILE"] = os.path.join(directory, "%m.profraw")
    started = time.time()
    process = subprocess.run(
        [tree["ctest"], "--test-dir", build, "-I", "%d,%d" % (index, index),
         "--output-on-failure"],
        capture_output=True, text=True, errors="replace", env=environment)
    match = _STATUS.search(process.stdout)
    text = match.group(1) if match else ""
    if "Passed" in text:
        status = "passed"
    elif "Skipped" in text or "Not Run" in text and process.returncode == 0:
        status = "skipped"
    else:
        status = "failed"
    profiles = sorted(
        os.path.join(directory, entry) for entry in os.listdir(directory)
        if entry.endswith(".profraw"))
    return {"name": name, "status": status, "seconds": round(time.time() - started, 2),
            "profiles": profiles, "output": process.stdout[-4000:] if status == "failed" else ""}


def merge_profiles(tree, profiles, output):
    for path in profiles:
        # llvm-profdata merges an empty file without a word.
        if not os.path.isfile(path) or os.path.getsize(path) == 0:
            raise GateError("the profile %s is %s: the process that wrote it did not finish. "
                            "Run the tests again." % (
                                path, "empty" if os.path.isfile(path) else "missing"))
    listing = output + ".inputs"
    with open(listing, "w", encoding="utf-8") as handle:
        handle.write("\n".join(profiles) + "\n")
    tool([tree["llvm_profdata"], "merge", "-o", output, "-f", listing],
         "the merge of %d profiles" % len(profiles))


def export(tree, profile, objects=None):
    # Without the expanded regions of every macro use: they are not read, and
    # they are most of the output.
    command = [tree["llvm_cov"], "export", "-skip-expansions", "-instr-profile=" + profile]
    for path in objects or tree["objects"]:
        command += ["-object", path]
    return json.loads(tool(command, "the counts (llvm-cov export)").stdout)


def demangler(tree):
    filt = tree.get("llvm_cxxfilt")
    if not filt or not os.path.isfile(filt):
        return None

    def demangle(symbols):
        # A function with internal linkage is named <file>:<symbol>.
        prefixes, bare = [], []
        for symbol in symbols:
            prefix, _, rest = symbol.rpartition(":")
            if prefix and not prefix.endswith(":") and rest.startswith("_Z"):
                prefixes.append(prefix + ":")
                bare.append(rest)
            else:
                prefixes.append("")
                bare.append(symbol)
        output = tool([filt], "the names of the functions",
                      text_in="\n".join(bare) + "\n").stdout.split("\n")
        return [prefix + name for prefix, name in zip(prefixes, output)]
    return demangle


def measure(tree, profiles, work, name):
    profile = os.path.join(work, name + ".profdata")
    merge_profiles(tree, profiles, profile)
    return Measurement(export(tree, profile), tree["source_dir"], bodies_of_tree(tree),
                       demangler(tree))


_LINE_OF_VIEW = re.compile(r"^ *(\d+)\|([ 0-9.kMGTPEZY]*)\|")


def line_view_disagreements(tree, work, name, measurement):
    """Compares the count this script gives every line (line_counts(), from
    the segments) with what llvm-cov's own line view prints for it: whether
    the line has a count, and whether the count is zero. Returns (lines
    compared, [(file, line, llvm-cov's count, this script's count)])."""
    command = [tree["llvm_cov"], "show", "-instr-profile=" + os.path.join(work, name + ".profdata"),
               "-show-instantiations=false", "-show-expansions=false", "-show-branches=count",
               "-use-color=false"]
    for path in tree["objects"]:
        command += ["-object", path]
    process = tool(command, "llvm-cov's own line view (llvm-cov show)")
    prefix = os.path.join(os.path.realpath(tree["source_dir"]), "")
    compared, differences = 0, []
    relative = None
    for line in process.stdout.split("\n"):
        # The view of a file starts with the name of the file and a colon.
        if line.endswith(":") and os.path.isabs(line[:-1]) and os.path.isfile(line[:-1]):
            name = os.path.realpath(line[:-1])
            relative = name[len(prefix):].replace(os.sep, "/") if name.startswith(prefix) else None
            continue
        match = _LINE_OF_VIEW.match(line)
        if not match or relative not in measurement.counts:
            continue
        number, shown = int(match.group(1)), match.group(2).strip()
        mine = measurement.counts[relative].get(number)
        compared += 1
        if (shown == "") != (mine is None) or (shown != "" and (shown == "0") != (mine == 0)):
            differences.append((relative, number, shown, mine))
    return compared, differences


def largest_child_megabytes():
    """The largest resident size of any process this script waited for."""
    try:
        import resource
    except ImportError:  # not a POSIX system
        return 0.0
    peak = resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss
    return round(peak / (1 << 20 if sys.platform == "darwin" else 1 << 10), 1)


# --- Commands ----------------------------------------------------------------

def command_verify(arguments):
    document = load_list(arguments.list)
    errors = check_list(document)
    if not errors:
        errors = check_against_sources(document, ROOT)
    if errors:
        print("%s:" % shown(arguments.list))
        for error in errors:
            print("  " + error)
        print("%d errors. An entry has a category and a reason, and an item names its code by "
              "the text of the source: after an edit of that text the entry has to follow "
              "(docs/testing.md, \"Source coverage\")." % len(errors))
        return 1
    print_list_summary(document)
    print("The list is well formed, and every item names text that the function or the "
          "macro it names has in its source file. Whether that code is executed is measured "
          "by `tools/coverage_gate.py run`.")
    return 0


def print_list_summary(document):
    print("%-15s %7s %6s  %s" % ("category", "entries", "items", ""))
    for category, text in CATEGORIES.items():
        entries = [e for e in document["entries"] if e.get("category") == category]
        print("%-15s %7d %6d  %s" % (category, len(entries),
                                      sum(len(e["items"]) for e in entries), text))
    restricted = [e for e in document["entries"] if e.get("platforms")]
    print("%d entries, %d items; %d entries hold on some platforms only"
          % (len(document["entries"]), sum(len(e["items"]) for e in document["entries"]),
             len(restricted)))


def selected_tests(tree, build, document, arguments):
    names = list_tests(tree, build)
    excluded = {entry["test"]: entry["reason"] for entry in document.get("excluded_tests", [])}
    pattern = re.compile(arguments.tests) if arguments.tests else None
    without = re.compile(arguments.not_tests) if arguments.not_tests else None
    selected, left_out = [], []
    for index, name in enumerate(names, 1):
        if name in excluded:
            left_out.append({"name": name, "status": "excluded", "reason": excluded[name]})
        elif name.startswith("bench."):
            left_out.append({"name": name, "status": "excluded",
                             "reason": "a benchmark, not a test of the library: a line that "
                                       "only a benchmark executes is not tested"})
        elif (pattern and not pattern.search(name)) or (without and without.search(name)):
            left_out.append({"name": name, "status": "not selected",
                             "reason": "--tests, --not-tests"})
        else:
            selected.append((index, name))
    unknown = sorted(set(excluded) - set(names))
    return selected, left_out, unknown


def command_run(arguments):
    started = time.time()
    build = os.path.abspath(arguments.build)
    tree = load_tree(build)
    platform = platform_of(tree)
    if not arguments.report_only:
        require_recorded_platform(platform)
    document = load_list(arguments.list)
    selection = bool(arguments.tests or arguments.not_tests)
    if selection and arguments.update:
        raise GateError("--update writes the list of the whole quick tier: not with --tests "
                        "or --not-tests")
    errors = check_list(document)
    if errors and not arguments.update and not arguments.report_only:
        print("%s:" % shown(arguments.list))
        for error in errors:
            print("  " + error)
        return 1
    # A run of a part of the tier keeps the profiles of the last whole run.
    work = os.path.join(build, "coverage")
    store = os.path.join(work, "selection") if selection and not arguments.reuse else work
    if not arguments.reuse:
        shutil.rmtree(store, ignore_errors=True)
    os.makedirs(os.path.join(store, "profiles"), exist_ok=True)

    selected, left_out, unknown = selected_tests(tree, build, document, arguments)
    print("coverage tree: %s; platform %s; %s %s; %d tests, %d at a time"
          % (os.path.relpath(build), platform, tree["cxx_compiler_id"],
             tree["cxx_compiler_version"], len(selected), arguments.jobs))
    if selection:
        print("A PART OF THE QUICK TIER (--tests, --not-tests): %d tests are left out. What "
              "follows is what the gate would say of a tier without them."
              % sum(1 for entry in left_out if entry["status"] == "not selected"))
    reasons = {}
    for entry in left_out:
        if entry["status"] == "excluded":
            reasons.setdefault(entry["reason"], []).append(entry["name"])
    for reason, names in reasons.items():
        print("  not run: %s\n      %s" % (", ".join(names), reason))
    results = []
    if arguments.reuse:
        stored = os.path.join(work, "tests.json")
        if not os.path.isfile(stored):
            raise GateError("--reuse: %s has no profiles of an earlier run" % build)
        require_objects_of_the_run(tree, work)
        with open(stored, encoding="utf-8") as handle:
            wanted = {name for _, name in selected}
            results = [r for r in json.load(handle) if r["name"] in wanted]
        print("  no test is run: the profiles of the last whole run are used (--reuse)")
    else:
        objects = objects_identity(tree)
        with concurrent.futures.ThreadPoolExecutor(arguments.jobs) as pool:
            futures = [pool.submit(run_test, tree, build, index, name,
                                   os.path.join(store, "profiles", "%03d" % index))
                       for index, name in selected]
            for future in futures:
                result = future.result()
                results.append(result)
                if arguments.verbose or result["status"] != "passed":
                    print("  %-8s %7.1f s  %s" % (result["status"], result["seconds"],
                                                  result["name"]))
        if objects_identity(tree) != objects:
            raise GateError("the library was built again while the tests ran: their profiles "
                            "are of two builds. Run the tests again.")
        with open(os.path.join(store, "tests.json"), "w", encoding="utf-8") as handle:
            json.dump(results, handle, indent=1)
        with open(os.path.join(store, "objects.json"), "w", encoding="utf-8") as handle:
            json.dump(objects, handle, indent=1)
    tests_seconds = time.time() - started

    failed = [r for r in results if r["status"] == "failed"]
    skipped = [r for r in results if r["status"] == "skipped"]
    contributing = [r for r in results if r["profiles"]]
    profiles = [path for r in results for path in r["profiles"]]
    print("%d tests passed, %d reported themselves as skipped, %d failed; %d of the %d wrote a "
          "profile"
          % (len(results) - len(failed) - len(skipped), len(skipped), len(failed),
             len(contributing), len(results)))
    if not profiles:
        raise GateError("no test wrote a profile: is %s a coverage tree?" % build)
    measurement = measure(tree, profiles, store, "all")
    measured = measurement.items()
    # (--report-only compares nothing: the platform may be one without a list.)
    unlisted, stale = ([], []) if arguments.report_only else compare(
        document, measured, platform)
    partly = measurement.partly_executed()

    print()
    print("%-28s %15s %15s %15s %15s" % ("file", "lines", "regions", "branches", "functions"))
    for relative in sorted(measurement.summary):
        summary = measurement.summary[relative]
        print("%-28s %15s %15s %15s %15s" % ((relative,) + tuple(
            "%d of %d" % (summary[key]["covered"], summary[key]["count"])
            for key in ("lines", "regions", "branches", "functions"))))
    for relative in sorted(measurement.reported_only):
        summary = measurement.reported_only[relative]
        print("%-28s %15s   (compiled into the caller: reported, not gated)" % (
            relative, "%d of %d" % (summary["lines"]["covered"], summary["lines"]["count"])))
    print("(llvm-cov's own counts. Its lines are those of function bodies; its branches are "
          "counted once per instantiation.)")
    kinds = {}
    for item, _ in measured:
        kinds[kind_of(item)] = kinds.get(kind_of(item), 0) + 1
    instantiations = measurement.instantiations()
    compiled = sum(1 for function in measurement.functions.values() if function.records)
    print("function bodies in the tokens of the two translation units: %d in %s, %d of them "
          "with code and counters" % (len(measurement.functions), GATED_PREFIX, compiled))
    print("not executed: %d functions without code (templates that nothing uses), %d never "
          "called, %d instantiations never called (of %d, of %d templates), %d runs of lines "
          "(%d lines), %d outcomes of conditions, %d parts of lines: %d items"
          % (kinds.get("not_compiled", 0), kinds.get("not_called", 0),
             kinds.get("instantiation", 0),
             sum(entry["instantiations"] for entry in instantiations), len(instantiations),
             kinds.get("lines", 0),
             sum(len(item["lines"]) for item, _ in measured if "lines" in item),
             kinds.get("branch", 0), kinds.get("region", 0), len(measured)))
    print("not items: %d outcomes of conditions that one instantiation of a template or one "
          "expansion of a macro never has and another has (the result file lists them)"
          % len(partly))

    by_test = None
    if arguments.by_test or (stale and not arguments.no_attribution and not arguments.update):
        by_test = attribute(tree, store, contributing, measurement, arguments.by_test)

    result = {
        "platform": platform,
        "compiler": "%s %s" % (tree["cxx_compiler_id"], tree["cxx_compiler_version"]),
        "whole_quick_tier": not selection,
        "compared_with_the_list": not arguments.report_only,
        "tests": [{"name": r["name"], "status": r["status"], "seconds": r["seconds"],
                   "profiles": len(r["profiles"])} for r in results] + left_out,
        "summary": measurement.summary,
        "function_bodies": {"found": len(measurement.functions), "with_code": compiled},
        "not_gated": measurement.reported_only,
        "not_executed": [dict(item, line=line) for item, line in measured],
        "instantiations": instantiations,
        "in_one_instantiation_or_expansion_only": partly,
        "not_on_the_list": [dict(item, line=line) for item, line in unlisted],
        "on_the_list_and_not_measured": [
            {"entry": entry["id"], "item": item, "measurement": measurement.locate(item)[1]}
            for entry, item in stale],
        "seconds": {"tests": round(tests_seconds, 1), "all": round(time.time() - started, 1)},
        "largest_child_megabytes": largest_child_megabytes(),
    }
    if arguments.by_test:
        result["by_test"] = by_test["summary"]
    if arguments.result:
        with open(arguments.result, "w", encoding="utf-8") as handle:
            json.dump(result, handle, indent=1)
            handle.write("\n")
        print("result: %s" % arguments.result)
    if arguments.by_test:
        print_by_test(by_test)
    if arguments.who:
        print_who(tree, store, contributing, arguments.who)

    def cost():
        print("time: %.0f s for the tests, %.0f s in all; largest process %.0f MB"
              % (tests_seconds, time.time() - started, largest_child_megabytes()))

    status = 0
    if failed:
        status = 1
        print()
        print("FAILED TESTS in the coverage tree: their counts are not a measurement of a "
              "passing suite.")
        for r in failed:
            print("  %s\n%s" % (r["name"], "\n".join(
                "      " + line for line in r["output"].split("\n")[-25:] if line.strip())))
        if any(not r["name"].startswith("coverage.") for r in failed):
            print("  If a test of the object code itself (its symbols, its layout) fails here "
                  "because the counters change that code, name it in \"excluded_tests\" of "
                  "the list, with the reason. (library.budgets compares no size and no frame "
                  "in this tree: if it is the one that failed, its own lines above say why. "
                  "It holds the header and the exported functions here as in every tree, "
                  "and fails as well on a tools/budgets.json that `record` did not write "
                  "and on a library without counters.)")
    if unknown:
        status = 1
        print()
        print("\"excluded_tests\" names tests that the tree does not have: %s"
              % ", ".join(unknown))

    if arguments.report_only:
        print()
        print("--report-only: the measurement is not compared with the list.")
        cost()
        return status

    if unlisted:
        status = 1
        print()
        print("NOT EXECUTED AND NOT ON THE LIST (%d): the quick tier does not execute this code, "
              "and %s does not say why." % (len(unlisted), shown(arguments.list)))
        for item, line in unlisted:
            print("  %s:%d" % (item["file"], line))
            print("    " + describe_item(item).replace("\n", "\n    "))
        print("  Either a test of the quick tier has to reach it (new code comes with its "
              "test; a test that was removed took its coverage with it), or it gets an entry "
              "with the reason: `tools/coverage_gate.py run --build %s --update` adds the "
              "entries, and you write the category and the reason."
              % os.path.relpath(build))
    if stale:
        status = 1
        print()
        print("ON THE LIST, AND NOT WHAT THE MEASUREMENT HAS (%d): the list has to follow."
              % len(stale))
        for entry, item in stale:
            line, said = measurement.locate(item)
            print("  entry %s (%s)" % (entry["id"], entry.get("category")))
            print("    " + describe_item(item).replace("\n", "\n    "))
            print("    now: %s%s" % ("%s:%d: " % (item["file"], line) if line else "", said))
            if by_test is not None:
                tests = sorted({test for place in measurement.places(item)
                                for test in by_test["executed_by"].get(place, [])})
                if tests:
                    print("    executed by: %s" % ", ".join(tests[:12]) +
                          (" and %d more" % (len(tests) - 12) if len(tests) > 12 else ""))
        print("  If the code is executed now, the entry goes (`--update` removes it). If the "
              "text of the line or of the declaration changed, the entry names the new text.")
    if arguments.update:
        proposal = updated_list(document, measured, platform, measurement.locate)
        write_list(proposal, arguments.list)
        missing = [e["id"] for e in proposal["entries"] if e.get("category") not in CATEGORIES]
        print()
        print("--update: wrote %s (%d entries)." % (shown(arguments.list),
                                                    len(proposal["entries"])))
        if missing:
            print("  %d new entries have no category and no reason yet, and the list is not "
                  "valid until they have: %s" % (len(missing), ", ".join(missing)))
            return 1
        return 1 if failed or unknown else 0
    if status and arguments.result and not selection:
        proposal = os.path.splitext(arguments.result)[0] + ".proposed-list.json"
        write_list(updated_list(document, measured, platform, measurement.locate), proposal)
        print()
        print("What --update would write is in %s." % proposal)
    print()
    if status == 0:
        print("%s executes every function, every line and every outcome of a condition that "
              "the compiler made code for in %s, except the %d items of the list that hold on "
              "%s, and it executes none of those. %d of the %d function bodies that the "
              "preprocessor keeps there have no code (nothing uses the template); they are "
              "among the items. Not seen: code that an #if leaves out; which outcomes one "
              "instantiation of a template has; a condition that is an operand of & or | "
              "(docs/testing.md, \"What it cannot show\")."
              % ("This part of the quick tier" if selection else "The quick tier",
                 GATED_PREFIX, len(measured), platform, len(measurement.functions) - compiled,
                 len(measurement.functions)))
    cost()
    return status


def attribute(tree, work, contributing, measurement, everything):
    """Which test executes what: one export per test that wrote a profile.

    A place is (file, line) for a line with code, (file, line, column,
    outcome) for an outcome of a condition, (file, line, symbol) for a
    function or an instantiation that is entered."""
    executed_by = {}
    per_test = {}
    for r in contributing:
        one = measure(tree, r["profiles"], work, "one")
        covered = set()
        for relative, counts in one.counts.items():
            for line, count in counts.items():
                if count > 0 and has_code(one.sources[relative].text(line)):
                    covered.add((relative, line))
        for (where, line1, column1, _, _), (true, false) in one.branches.items():
            if true:
                covered.add((where, line1, column1, "true"))
            if false:
                covered.add((where, line1, column1, "false"))
        for function in one.functions.values():
            for symbol, count in function.records:
                if count > 0:
                    covered.add((function.file, function.start[0], symbol))
        per_test[r["name"]] = covered
        for place in covered:
            executed_by.setdefault(place, []).append(r["name"])
    summary = []
    if everything:
        for r in contributing:
            name = r["name"]
            covered = per_test[name]
            summary.append({
                "test": name,
                "lines": sum(1 for place in covered if len(place) == 2),
                "outcomes": sum(1 for place in covered if len(place) == 4),
                "instantiations": sum(1 for place in covered if len(place) == 3),
                "alone": sorted((list(place) for place in covered
                                 if executed_by[place] == [name]), key=repr),
            })
    return {"executed_by": executed_by, "summary": summary, "measurement": measurement}


def print_who(tree, work, contributing, text):
    """Which tests enter the functions and instantiations whose name contains
    `text`, and which outcomes the conditions in them have in each test."""
    print()
    print("WHO: the tests that enter a function or instantiation whose name contains %r, with "
          "the outcomes of its conditions (line: true/false)." % text)
    for r in contributing:
        one = measure(tree, r["profiles"], work, "one")
        for symbol, count, own in sorted(one._records):
            if text not in symbol or count == 0:
                continue
            outcomes = ", ".join(
                "%d `%s`: %d/%d" % (place[1], one.sources[place[0]].span(*place[1:])[:40],
                                    true, false) for place, true, false in own)
            print("  %s: %s, entered %d times\n      %s" % (r["name"], symbol, count, outcomes))


def print_by_test(by_test):
    measurement = by_test["measurement"]
    print()
    print("BY TEST: what each test executes (lines with code; outcomes of conditions; "
          "functions and instantiations), and what no other test executes.")
    print("%-62s %6s %9s %14s   %s" % ("test", "lines", "outcomes", "instantiations",
                                        "executed by this test alone"))
    for entry in by_test["summary"]:
        alone = entry["alone"]
        counts = (sum(1 for place in alone if len(place) == 2),
                  sum(1 for place in alone if len(place) == 4),
                  sum(1 for place in alone if len(place) == 3))
        print("%-62s %6d %9d %14d   %s" % (
            entry["test"], entry["lines"], entry["outcomes"], entry["instantiations"],
            "%d lines, %d outcomes, %d instantiations" % counts if any(counts) else "-"))
    for entry in by_test["summary"]:
        if not entry["alone"]:
            continue
        print()
        print("  only %s executes:" % entry["test"])
        for place in entry["alone"][:40]:
            source = measurement.sources[place[0]]
            if len(place) == 2:
                print("    %s:%d  %s" % (place[0], place[1], source.text(place[1])))
            elif len(place) == 4:
                print("    %s:%d:%d  the outcome %s of the condition on: %s" % (
                    place[0], place[1], place[2], place[3], source.text(place[1])))
            else:
                print("    %s:%d  %s" % (place[0], place[1], place[2]))
        if len(entry["alone"]) > 40:
            print("    ... and %d more (the result file has all of them)"
                  % (len(entry["alone"]) - 40))


def command_controls(arguments):
    """Negative controls of the gate, on the profiles of the last `run` (no
    test is run again): each changes one side of the comparison and passes
    only if the gate then reports exactly what was changed."""
    build = os.path.abspath(arguments.build)
    tree = load_tree(build)
    platform = platform_of(tree)
    require_recorded_platform(platform)
    document = load_list(arguments.list)
    work = os.path.join(build, "coverage")
    if not os.path.isfile(os.path.join(work, "tests.json")):
        raise GateError("%s has no profiles of a run: run `tools/coverage_gate.py run` first"
                        % build)
    require_objects_of_the_run(tree, work)
    with open(os.path.join(work, "tests.json"), encoding="utf-8") as handle:
        results = json.load(handle)
    profiles = [path for r in results for path in r["profiles"]]
    profile = os.path.join(work, "all.profdata")
    merge_profiles(tree, profiles, profile)
    exported = export(tree, profile)
    measurement = Measurement(exported, tree["source_dir"], bodies_of_tree(tree),
                              demangler(tree))
    measured = measurement.items()
    unlisted, stale = compare(document, measured, platform)
    if unlisted or stale:
        print("the gate does not pass on these profiles: run `tools/coverage_gate.py run` first")
        return 1
    failures = 0

    def control(name, passed, said):
        nonlocal failures
        print("%s  %s\n      %s" % ("ok    " if passed else "FAILED", name, said))
        failures += not passed

    # 0. The count of a line: this script's rule against llvm-cov's own view.
    compared, differences = line_view_disagreements(tree, work, "all", measurement)
    control("the count this script gives a line is the one of llvm-cov's own line view",
            compared >= sum(len(counts) for counts in measurement.counts.values()) and
            not differences,
            "%d lines compared (has the line a count; is it zero), %d differ%s"
            % (compared, len(differences),
               "".join("\n      %s:%d: llvm-cov %r, this script %r" % d
                       for d in differences[:10])))

    # 1. An entry removed from the list: its items are reported, and nothing else.
    here = [e for e in document["entries"] if platform in (e.get("platforms") or PLATFORMS)]
    victim = here[len(here) // 2]
    without = copy.deepcopy(document)
    without["entries"] = [e for e in without["entries"] if e["id"] != victim["id"]]
    unlisted, stale = compare(without, measured, platform)
    control("an item of the measurement that the list does not have is reported",
            not stale and sorted(item_key(i) for i, _ in unlisted) ==
            sorted(item_key(i) for i in victim["items"]),
            "without the entry %s: %d reported as not on the list, %d as stale"
            % (victim["id"], len(unlisted), len(stale)))

    # 2. An entry for code that is executed: reported as stale, and nothing else.
    executed = None
    for relative in sorted(measurement.sources):
        for line, count in sorted(measurement.counts[relative].items()):
            text = measurement.sources[relative].text(line)
            function = measurement.function_at(relative, line)
            if count > 0 and has_code(text) and function is not None and function.executed:
                places = places_of_lines(measurement.sources[relative], [text],
                                         function.start[0], function.end[0])
                if len(places) == 1:
                    executed = {"file": relative, "lines": [text]}
                    executed.update(function.context())
                    break
        if executed:
            break
    extra = copy.deepcopy(document)
    extra["entries"].append({"id": "control.executed", "category": "defensive",
                             "reason": "a control: this line is executed", "items": [executed]})
    unlisted, stale = compare(extra, measured, platform)
    line, said = measurement.locate(executed)
    control("an entry of the list for a line that is executed is reported",
            not unlisted and len(stale) == 1 and stale[0][0]["id"] == "control.executed" and
            said.startswith("executed"),
            "an entry for `%s` in %s(): %d stale, of which the measurement says: %s"
            % (executed["lines"][0], executed["function"], len(stale), said))

    # 3. Tests left out: what only they execute is reported as not on the
    #    list. The tests are those of --without, or all the tests that execute
    #    the line, outcome or instantiation that the fewest tests execute.
    contributing = [r for r in results if r["profiles"]]
    if arguments.without:
        pattern = re.compile(arguments.without)
        group = sorted(r["name"] for r in results if pattern.search(r["name"]))
        what = "the %d tests of --without" % len(group)
    else:
        executed_by = attribute(tree, work, contributing, measurement, False)["executed_by"]
        place, group = min(executed_by.items(), key=lambda pair: (len(pair[1]), repr(pair[0])))
        what = "the %d tests that execute %s:%d (%s)" % (
            len(group), place[0], place[1], ", ".join(sorted(group)))
    rest = [path for r in results if r["name"] not in group for path in r["profiles"]]
    if not group or not rest:
        raise GateError("--without leaves out no test, or every test that wrote a profile")
    partial = measure(tree, rest, work, "without")
    unlisted, stale = compare(document, partial.items(), platform)
    control("tests that are removed take their coverage with them",
            bool(unlisted) and not stale,
            "without %s: %d items are not executed any more and not on the list%s"
            % (what, len(unlisted),
               ", the first: " + describe_item(unlisted[0][0]).replace("\n", " | ")
               if unlisted else " (other tests execute all of it)"))

    # 4. A function that the compiler makes no code for: llvm-cov's counts
    #    without every record of one template that is entered and has no
    #    item of the list in it. What is left is what llvm-cov says of a
    #    template that nothing instantiates: nothing. The gate must report
    #    that function, as one without code, and nothing else.
    listed = {(item["file"], item.get("function")) for entry in here for item in entry["items"]}
    relative_of = relative_to(tree["source_dir"])

    def conditions_are_its_own(key, function):
        # (A condition of a macro is counted for every function that uses
        # the macro: without one of them an outcome could be missing.)
        return all(relative_of(record["filenames"][branch[6]]) == function.file and
                   function.start[0] <= branch[0] <= function.end[0]
                   for record in measurement.records_of[key]
                   for branch in record.get("branches", []))

    key, template = next(
        ((key, function) for key, function in sorted(measurement.functions.items())
         if function.templated and function.executed and not function.ambiguous and
         (function.file, function.name) not in listed and
         conditions_are_its_own(key, function)), (None, None))
    if template is None:
        raise GateError("no template that is entered and has no item of the list in it")
    removed_records = measurement.records_of[key]
    without = {"data": [dict(exported["data"][0], functions=[
        record for record in exported["data"][0]["functions"]
        if not any(record is one for one in removed_records)])]}
    removed = len(exported["data"][0]["functions"]) - len(without["data"][0]["functions"])
    blind = Measurement(without, tree["source_dir"], bodies_of_tree(tree), demangler(tree))
    unlisted, stale = compare(document, blind.items(), platform)
    control("a function that the compiler makes no code for is reported",
            removed == len(template.records) > 0 and not stale and
            [item for item, _ in unlisted] ==
            [{"file": template.file, "function": template.name, "not_compiled": True}],
            "without llvm-cov's %d records of %s() in %s, which is all it would have of a "
            "template that nothing instantiates: %d reported as not on the list%s, %d as stale"
            % (removed, template.name, template.file, len(unlisted),
               " (" + describe_item(unlisted[0][0]).split(": ", 1)[1][:40] + "...)"
               if unlisted else "", len(stale)))
    # 5. No noise from threads: the test that calls the library from several
    #    threads at once is measured the same every time. (This control runs
    #    that test again; the others run nothing.)
    names = list_tests(tree, build)
    if arguments.threads_test not in names:
        raise GateError("the tree has no test %s" % arguments.threads_test)
    index = names.index(arguments.threads_test) + 1
    seen = {}
    statuses = set()
    for repeat in range(arguments.repeats):
        directory = os.path.join(work, "repeat", "%02d" % repeat)
        shutil.rmtree(directory, ignore_errors=True)
        result = run_test(tree, build, index, arguments.threads_test, directory)
        statuses.add(result["status"])
        one = measure(tree, result["profiles"], work, "repeat")
        executed = frozenset(
            [(relative, line) for relative, counts in one.counts.items()
             for line, count in counts.items() if count] +
            [place + (bool(true), bool(false)) for place, (true, false) in one.branches.items()])
        seen.setdefault(executed, []).append(repeat)
    control("a test that calls the library from several threads is measured the same every time",
            len(seen) == 1 and statuses == {"passed"},
            "%d runs of %s: %d different sets of executed lines and outcomes (the counters are "
            "atomic; without -fprofile-update=atomic such a test loses updates)"
            % (arguments.repeats, arguments.threads_test, len(seen)))

    print("%d of 6 controls failed" % failures if failures else
          "6 controls passed: the counts are llvm-cov's, the gate reports each change of the "
          "list or of the tests and only that change, it reports a function without code, "
          "and threads make no noise")
    return 1 if failures else 0


def main():
    parser = argparse.ArgumentParser(
        description=__doc__.split("\n")[0], epilog="See the docstring of this file.")
    commands = parser.add_subparsers(dest="command", required=True)
    verify = commands.add_parser("verify", help="the list against the sources; builds nothing")
    run = commands.add_parser("run", help="measure, and compare with the list")
    controls = commands.add_parser("controls", help="negative controls on the last run")
    for command in (verify, run, controls):
        command.add_argument("--list", default=DEFAULT_LIST,
                             help="the list (default: tests/coverage/uncovered.json)")
    for command in (run, controls):
        command.add_argument("--build", default=os.path.join(ROOT, "build-coverage"),
                             help="the coverage tree (default: build-coverage)")
    run.add_argument("--jobs", type=int, default=2, help="tests at a time (default 2)")
    run.add_argument("--tests", help="only the tests whose name matches this expression")
    run.add_argument("--not-tests", help="without the tests whose name matches this expression")
    run.add_argument("--report-only", action="store_true",
                     help="measure and report; compare nothing with the list")
    run.add_argument("--update", action="store_true",
                     help="rewrite the list from the measurement (new entries without a reason)")
    run.add_argument("--by-test", action="store_true",
                     help="also say what each test executes, and what it alone executes")
    run.add_argument("--who", metavar="TEXT",
                     help="also say which tests enter the functions whose name contains TEXT, "
                          "and with which outcomes of their conditions")
    run.add_argument("--no-attribution", action="store_true",
                     help="do not look for the tests that execute a stale entry")
    run.add_argument("--reuse", action="store_true",
                     help="run no test: use the profiles of the last run")
    run.add_argument("--result", help="write the machine-readable result to this file")
    run.add_argument("--verbose", action="store_true", help="print every test")
    controls.add_argument("--without",
                          help="the tests to leave out in the fourth control, as an expression")
    controls.add_argument("--threads-test", default="library.threads",
                          help="the test that the last control repeats (default "
                               "library.threads)")
    controls.add_argument("--repeats", type=int, default=10,
                          help="how often it is repeated (default 10)")
    arguments = parser.parse_args()
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(line_buffering=True)
    try:
        if arguments.command == "verify":
            return command_verify(arguments)
        if arguments.command == "run":
            return command_run(arguments)
        return command_controls(arguments)
    except ListError as error:
        print(error)
        return 1
    except GateError as error:
        sys.stdout.flush()
        print("coverage_gate.py: NOT MEASURED (this says nothing about the tests): %s" % error,
              file=sys.stderr)
        return 2
    except Exception:   # an error of this script: not a finding either
        sys.stdout.flush()
        traceback.print_exc()
        print("coverage_gate.py: NOT MEASURED: an error of the script itself (above)",
              file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
