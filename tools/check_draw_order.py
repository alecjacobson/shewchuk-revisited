#!/usr/bin/env python3
"""No expression makes two draws from a random stream in an order that the compiler chooses.

    tools/check_draw_order.py PATH...            # the check, on C++ sources
    tools/check_draw_order.py --planted PATH...  # the same sources and two statements that
                                                 # must be reported, and nothing else
    tools/check_draw_order.py --self-test        # the check on snippets whose verdict is known

PATH: a file, or a directory, which stands for its *.cpp and *.h files (not
those of its subdirectories).

The inputs of the tests come from deterministic streams (the class Rng of
tests/generators.h), and tests/generators.h states the rule that keeps them
the same for every compiler: no expression makes two generator calls whose
order is unspecified. C++ leaves the order open in which the operands of
`+`, `*`, `==` and the arguments of a call are evaluated, so

    offset = r.range(-8, 8) * multiple + r.range(-1, 1);
    x = double_at(r, r.range(low, high), r.coin() ? 1 : 53);

each stand for two programs. A test that records hashes of its inputs sees
that only when two compilers choose differently, and every compiler tried
evaluated the first of these two lines from left to right. Both stood in the
metamorphic tests: the second was found when the counts of two compilers
differed on a hosted runner, the first by a reviewer reading every draw.
This script reads for the reviewer.

WHAT A DRAW IS. In the files given:
  - a call of a member function of a stream class, Rng or the Random of
    tests/search_filter_extremes.cpp (`.u64(`, `.below(`, `.range(`,
    `.coin(`, `.unit(`, `.symmetric(`, `.with_exponent(`,
    `.with_exponent_short(`, `.next(`), on any object;
  - a call that is handed a stream: one of its arguments names a variable
    declared as an Rng or a Random (`f(r, 3)`, `family.fn(rng, one)`,
    `g(rng_[pred])`), in the same file or in a file given that it includes
    (the `r` of another file may be a point here);
  - a call, by name, of a function or a named lambda defined in the files
    whose body makes a draw (found to a fixed point, over all the files: two
    functions of one name in two files count as one).
A draw made any other way is not seen: through a callback that is handed no
stream, in a function defined in a file that was not given, or from a
generator that is not one of the two classes (the triangulator of
tests/delaunay.cpp steps a counter of its own, in a statement of its own).

WHAT IS REPORTED. Two draws in one statement, unless what stands between
them fixes their order or excludes one of them:
  - `;`, and the end of the head of `if`, `while`, `switch` and `for`;
  - `&&`, `||`, and `?` or `:` of a conditional expression, at the level
    of brackets that holds both draws;
  - the comma between two declarators, between the elements of a list in
    braces, and the comma operator outside any bracket;
  - a call and the draws inside its own argument list: the arguments are
    evaluated before the function is entered; and a call that directly
    follows the brackets the other draw is in (`table[r.below(3)](r, x)`).
Everything else is reported: two operands of an operator, two arguments of
one call, two indices, the two sides of an assignment (since C++17 the
right side is evaluated first, which no reader expects), `<<`. Brackets do
not sequence: `(r.coin() ? 1 : 2) * r.range(1, 3)` is reported. The body of
a lambda is a list of statements of its own.

The check errs to that side on purpose, and it reads the source as text
with a small parser of brackets and statements, not as C++: a statement it
cannot read (a comma next to a `<` that may open a template argument list,
a `;` inside brackets, brackets that do not match) is reported and fails
the check. Nothing is skipped. A report that is wrong about the language is
answered by writing two statements.

--planted is the negative control of a check on many files: the same files
are read, and with them a source that is made up here and that draws twice
in the arguments of one call and hands one stream to two operands of a sum.
It passes if exactly those two statements are reported: the check, on these
files, can fail, and nothing else in them is reported.

Exit status: 0 nothing to report (--planted: the two planted statements
and nothing else), 1 a report or a file that cannot be read, 2 usage.
"""
import os
import re
import sys

# The classes whose objects are streams, and their member functions that draw:
# Rng (tests/generators.h) and Random (tests/search_filter_extremes.cpp).
STREAM_TYPES = {"Rng", "Random"}
RNG_METHODS = {"u64", "below", "range", "coin", "unit", "symmetric", "with_exponent",
               "with_exponent_short", "next"}
ACCESS = {"public", "private", "protected"}
CONTROL = {"if", "while", "for", "switch"}
SCOPES = {"struct", "class", "namespace", "enum", "union", "extern"}
# Tokens after which `{` opens a list of statements, not a list of values.
BLOCK_AFTER = {"else", "do", "try", "const", "noexcept", "mutable", "override", "final", ":"}
ASSIGNMENTS = {"=", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<=", ">>="}
KEYWORDS = CONTROL | SCOPES | {
    "else", "do", "try", "catch", "return", "case", "default", "break", "continue", "const",
    "constexpr", "static", "inline", "auto", "void", "bool", "char", "int", "long", "short",
    "unsigned", "signed", "float", "double", "template", "typename", "using", "new", "delete",
    "sizeof", "this", "true", "false", "nullptr", "operator", "public", "private", "protected",
    "explicit", "virtual", "friend", "typedef", "volatile", "mutable", "noexcept", "throw",
    "static_cast", "const_cast", "reinterpret_cast", "dynamic_cast", "goto"}

PUNCTUATORS = sorted(
    ["<<=", ">>=", "<=>", "->*", "...", "::", "->", ".*", "++", "--", "<<", ">>", "<=", ">=", "==",
     "!=", "&&", "||", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^="], key=len, reverse=True)

TOKEN = re.compile(
    r"""(?P<space>\s+)
      | (?P<line_comment>//[^\n]*)
      | (?P<block_comment>/\*.*?\*/)
      | (?P<raw_string>(?:u8|[uUL])?R"(?P<delimiter>[^()\\\s]*)\(.*?\)(?P=delimiter)")
      | (?P<string>(?:u8|[uUL])?"(?:[^"\\\n]|\\.)*")
      | (?P<number>\.?[0-9](?:[eEpP][+-]|[0-9a-zA-Z_.'])*)
      | (?P<character>(?:u8|[uUL])?'(?:[^'\\\n]|\\.)+')
      | (?P<name>[A-Za-z_][A-Za-z0-9_]*)
      | (?P<punctuator>%s|[^\sA-Za-z0-9_])
    """ % "|".join(re.escape(p) for p in PUNCTUATORS), re.S | re.X)


# Why the order of two draws is not fixed by the text.
OPERANDS = "they are operands of one operator, which the compiler evaluates in the order it chooses"
ARGUMENTS = "they are in two arguments of one call, which the compiler evaluates in the order it chooses"
INDICES = "they are separated by a comma inside one pair of square brackets"
ASSIGNMENT = ("they are on the two sides of an assignment: its right side is evaluated first "
              "since C++17, and in the order the compiler chose before")
NOT_READ = ("a comma and a '<' stand between them, and this check cannot tell the arguments of "
            "a template from two declarators")


class Unreadable(Exception):
    """The source is not of a form this check reads."""


class Token:
    def __init__(self, text, kind, line):
        self.text, self.kind, self.line = text, kind, line


class Group:
    """What stands between a pair of brackets.

    kind: "(" "[" and "{" (a list of values) hold items: tokens and groups.
    "block" (statements in braces) and "head" (of if, while, switch, for)
    hold statements, each a list of items. `is_lambda`: the block is the
    body of a lambda, which runs when the lambda is called."""

    def __init__(self, kind, line):
        self.kind, self.line = kind, line
        self.items, self.statements, self.is_lambda = [], [], False


def tokens_of(text):
    """The tokens of a C++ source: no comments, no preprocessor lines; literals as one token."""
    # A preprocessor directive, with its continuation lines, is not C++ text.
    text = re.sub(r"(?m)^[ \t]*#(?:[^\n\\]|\\.|\\\n)*", lambda m: "\n" * m.group().count("\n"), text)
    tokens, position, line = [], 0, 1
    while position < len(text):
        match = TOKEN.match(text, position)
        if not match:
            raise Unreadable("line %d: no token starts with %r" % (line, text[position:position + 10]))
        kind = match.lastgroup
        if kind == "delimiter":
            kind = "raw_string"
        if kind in ("name", "punctuator"):
            tokens.append(Token(match.group(), kind, line))
        elif kind in ("string", "raw_string", "character", "number"):
            tokens.append(Token('""' if "string" in kind else "0", "literal", line))
        line += match.group().count("\n")
        position = match.end()
    return tokens


class Parser:
    def __init__(self, tokens):
        self.tokens, self.position = tokens, 0

    def peek(self):
        return self.tokens[self.position] if self.position < len(self.tokens) else None

    def text(self):
        token = self.peek()
        return token.text if token else None

    def statements(self, closer):
        """Statements up to `closer`, which is consumed (None: the end of the file)."""
        result = []
        while True:
            if self.peek() is None:
                if closer is not None:
                    raise Unreadable("the file ends inside brackets: %r is missing" % closer)
                return result
            if self.text() == closer:
                self.position += 1
                return result
            if self.text() in (")", "]", "}"):
                raise Unreadable("line %d: %r closes nothing" % (self.peek().line, self.text()))
            statement = self.statement(closer)
            if statement:
                result.append(statement)

    def statement(self, closer):
        """One statement: up to its `;`, the end of a head, or the end of a block that ends it."""
        items = []
        while True:
            token = self.peek()
            if token is None or token.text == closer:
                return items
            if token.text == ";":
                self.position += 1
                return items
            if token.text == "(":
                if self.is_head(items):
                    # The head: statements of its own, and what follows is the next one.
                    self.position += 1
                    head = Group("head", token.line)
                    head.statements = self.statements(")")
                    items.append(head)
                    return items
                items.append(self.group("(", ")"))
            elif token.text == "[":
                items.append(self.group("[", "]"))
            elif token.text == "{":
                if self.opens_block(items):
                    items.append(self.block(items))
                    # `};` and `}(` go on (a class, a lambda that is assigned or called);
                    # anything else begins the next statement.
                    if self.text() not in (";", "(", ",", "."):
                        return items
                else:
                    items.append(self.group("{", "}"))
            elif token.text in (")", "]", "}"):
                raise Unreadable("line %d: %r closes nothing" % (token.line, token.text))
            else:
                items.append(token)
                self.position += 1

    @staticmethod
    def is_head(items):
        """Whether the `(` after these items opens the head of if, while, for or switch:
        the keyword stands at the start of the statement, behind `else` or behind a label."""
        words = [item.text if isinstance(item, Token) else None for item in items]
        if words[-2:] == ["if", "constexpr"]:
            words = words[:-1]
        return bool(words) and words[-1] in CONTROL and (
            len(words) == 1 or words[-2] in ("else", ":"))

    @staticmethod
    def opens_block(items):
        """Whether the `{` after these items of a statement opens statements."""
        if not items:
            return True
        last = items[-1]
        if isinstance(last, Group):
            return last.kind in ("(", "[")
        if last.text in BLOCK_AFTER:
            return True
        if Parser.before_return_type(items) is not None:
            return True
        # `struct Name {`, `enum class Name {`, `namespace {`, `extern "C" {`, and
        # the same behind `template <...>` or behind `private:` in a class;
        # not `struct Name name = {`.
        words = [item.text for item in items if isinstance(item, Token)]
        if len(words) > 2 and words[0] in ACCESS and words[1] == ":":
            words = words[2:]
        scope = words[0] in SCOPES or (words[0] == "template" and bool(SCOPES & set(words)))
        return scope and "=" not in words

    @staticmethod
    def before_return_type(items):
        """If these items end with the return type of a lambda or a function, `(...) -> Type`
        (also `(...) mutable -> Type`), the items in front of the `->`; otherwise None. The
        type is names, `::`, `*`, `&` and `const`, as in `-> Z` and `-> std::uint32_t*`."""
        back = len(items)
        while back > 0 and isinstance(items[back - 1], Token) and (
                items[back - 1].kind == "name" or items[back - 1].text in ("::", "*", "&")):
            back -= 1
        if back == len(items) or back < 2 or not (
                isinstance(items[back - 1], Token) and items[back - 1].text == "->"):
            return None
        before = [item for item in items[:back - 1]
                  if not (isinstance(item, Token) and item.text in ("mutable", "noexcept"))]
        if before and isinstance(before[-1], Group) and before[-1].kind == "(":
            return items[:back - 1]
        return None

    def block(self, before):
        opening = self.peek()
        self.position += 1
        block = Group("block", opening.line)
        # `[...] {`, `[...](...) {`, `[...](...) mutable {`, `[...](...) -> Type {`: the body
        # of a lambda.
        typed = self.before_return_type(before)
        before = [item for item in (before if typed is None else typed)
                  if not (isinstance(item, Token) and item.text in ("mutable", "noexcept"))]
        kinds = [item.kind if isinstance(item, Group) else None for item in before[-2:]]
        block.is_lambda = kinds[-1:] == ["["] or kinds == ["[", "("]
        block.statements = self.statements("}")
        return block

    def group(self, opener, closer):
        """A bracketed list of values: the arguments of a call, an index, a list in braces."""
        opening = self.peek()
        self.position += 1
        group = Group(opener, opening.line)
        while True:
            token = self.peek()
            if token is None:
                raise Unreadable("line %d: %r is not closed" % (opening.line, opener))
            if token.text == closer:
                self.position += 1
                return group
            if token.text == "(":
                group.items.append(self.group("(", ")"))
            elif token.text == "[":
                group.items.append(self.group("[", "]"))
            elif token.text == "{":
                last = group.items[-1] if group.items else None
                if (isinstance(last, Group) and last.kind in ("(", "[")) or (
                        isinstance(last, Token) and last.text in ("mutable", "noexcept")) or (
                        self.before_return_type(group.items) is not None):
                    group.items.append(self.block(group.items))
                else:
                    group.items.append(self.group("{", "}"))
            elif token.text in (";", ")", "]", "}"):
                raise Unreadable("line %d: %r inside %r ... %r, which opens in line %d" %
                                 (token.line, token.text, opener, closer, opening.line))
            else:
                group.items.append(token)
                self.position += 1


def stream_names(tokens):
    """The variables declared as a stream: `Rng& r`, `Rng rng(seed)`, `std::vector<Rng> rng_`,
    `Random& random`."""
    names = set()
    for index, token in enumerate(tokens):
        if token.text not in STREAM_TYPES:
            continue
        following = index + 1
        while following < len(tokens) and tokens[following].text in ("&", "*", ">", "const"):
            following += 1
        if following + 1 < len(tokens) and tokens[following].kind == "name" and (
                tokens[following].text not in KEYWORDS) and (
                tokens[following + 1].text in (",", ")", ";", "=", "(", "[", "{")):
            names.add(tokens[following].text)
    return names


def elements(items):
    """The items of a bracketed list, split at its commas."""
    parts, part = [], []
    for item in items:
        if isinstance(item, Token) and item.text == ",":
            parts.append(part)
            part = []
        else:
            part.append(item)
    return parts + [part]


INCLUDE = re.compile(r'(?m)^[ \t]*#[ \t]*include[ \t]*"([^"]+)"')


class Checker:
    def __init__(self):
        self.files = []  # (path, statements of the file, source lines)
        self.declared = []  # per file: the stream names it declares, the files it includes
        self.streams, self.drawing = set(), set()

    def read(self, path, text):
        tokens = tokens_of(text)
        self.declared.append((stream_names(tokens),
                              {name.replace("\\", "/").split("/")[-1]
                               for name in INCLUDE.findall(text)}))
        self.files.append((path, Parser(tokens).statements(None), text.split("\n")))

    def streams_of(self, index):
        """The names that are streams in the file with this index: those it declares and
        those declared in the files given that it includes, directly or not (a name that is
        a stream in an unrelated file may be a point or a row here)."""
        names = {path.replace("\\", "/").split("/")[-1]: number
                 for number, (path, _, _) in enumerate(self.files)}
        seen, queue = {index}, [index]
        while queue:
            for name in self.declared[queue.pop()][1]:
                if name in names and names[name] not in seen:
                    seen.add(names[name])
                    queue.append(names[name])
        return set().union(*(self.declared[number][0] for number in seen))

    # -- what a draw is ------------------------------------------------------

    def hands_a_stream(self, group):
        for part in elements(group.items):
            if any(isinstance(item, Token) and item.text in STREAM_TYPES for item in part):
                continue  # a parameter of a declaration, not an argument
            for index, item in enumerate(part):
                if not isinstance(item, Token) or item.text not in self.streams:
                    continue
                after = part[index + 1] if index + 1 < len(part) else None
                if not (isinstance(after, Token) and after.text in (".", "->")):
                    return True
        return False

    def draw_at(self, items, index):
        """Why the group items[index] is a draw, or None."""
        group = items[index]
        if not isinstance(group, Group) or group.kind != "(" or index == 0:
            return None
        callee = items[index - 1]
        if isinstance(callee, Token) and callee.kind == "name":
            before = items[index - 2] if index >= 2 else None
            if callee.text in RNG_METHODS and isinstance(before, Token) and before.text in (".", "->"):
                return "." + callee.text + "()"
            if callee.text in self.drawing:
                return callee.text + "(), whose body draws"
            if callee.text in KEYWORDS:
                return None
        elif not (isinstance(callee, Group) and callee.kind in ("(", "[")) and not (
                isinstance(callee, Token) and callee.text == ">"):
            return None
        if self.hands_a_stream(group):
            name = callee.text if isinstance(callee, Token) and callee.kind == "name" else "a call"
            return name + "(), which is handed a stream"
        return None

    def draws(self, items, path=()):
        """The draws of one statement: (path, why, line), in the order of the text.

        A path is the list of (items, index) from the statement down to the
        group that is the draw. Blocks and heads are statements of their own."""
        found = []
        for index, item in enumerate(items):
            if not isinstance(item, Group) or item.kind in ("block", "head"):
                continue
            here = path + ((items, index),)
            why = self.draw_at(items, index)
            if why:
                found.append((here, why, item.line))
            found += self.draws(item.items, here)
        return found

    def body_draws(self, statements):
        """Whether these statements, without the bodies of lambdas in them, make a draw."""
        for statement in statements:
            if self.draws(statement):
                return True
            for item in self.groups_of(statement):
                if item.kind == "head" or (item.kind == "block" and not item.is_lambda):
                    if self.body_draws(item.statements):
                        return True
        return False

    def groups_of(self, items):
        for item in items:
            if isinstance(item, Group):
                yield item
                if item.kind not in ("block", "head"):
                    yield from self.groups_of(item.items)

    def every_statement(self, statements):
        for statement in statements:
            yield statement
            for group in self.groups_of(statement):
                if group.kind in ("block", "head"):
                    yield from self.every_statement(group.statements)

    def definitions(self):
        """(name, body, index of its file) of every function and every named lambda."""
        for number, (_, statements, _) in enumerate(self.files):
            for statement in self.every_statement(statements):
                for index, item in enumerate(statement):
                    if not isinstance(item, Group) or item.kind != "block":
                        continue
                    # name(...) [const ...] { ... }   and   name = [...](...) { ... }
                    back = index - 1
                    while back >= 0 and isinstance(statement[back], Token) and (
                            statement[back].text in BLOCK_AFTER - {":"}):
                        back -= 1
                    if back < 1 or not isinstance(statement[back], Group):
                        continue
                    if item.is_lambda:
                        while back >= 0 and isinstance(statement[back], Group):
                            back -= 1
                        if back < 1 or statement[back].text != "=":
                            continue
                        back -= 1
                    else:
                        back -= 1
                    name = statement[back]
                    if isinstance(name, Token) and name.kind == "name" and name.text not in KEYWORDS:
                        yield name.text, item.statements, number

    def find_drawing_functions(self):
        definitions = list(self.definitions())
        streams = [self.streams_of(number) for number in range(len(self.files))]
        changed = True
        while changed:
            changed = False
            for name, body, number in definitions:
                self.streams = streams[number]
                if name not in self.drawing and self.body_draws(body):
                    self.drawing.add(name)
                    changed = True

    # -- two draws -----------------------------------------------------------

    @staticmethod
    def order_of(first, second, top_kind):
        """None if the order of two draws of one statement is fixed, or why it is not."""
        level = 0
        while level < len(first) and (first[level][0] is second[level][0] and
                                      first[level][1] == second[level][1]):
            level += 1
        if level == len(first):
            # The second is inside the argument list of the first, which is a
            # call: arguments are evaluated before the function is entered.
            return None
        items, low = first[level]
        high = second[level][1]
        kind = top_kind if level == 0 else first[level - 1][0][first[level - 1][1]].kind
        between = [item.text for item in items[low + 1:high] if isinstance(item, Token)]
        if not items[low + 1:high] and len(second) == level + 1:
            # f(...)(...), table[...](...): the second is the call of what the
            # first is part of.
            return None
        if "," in between:
            if kind == "(":
                return ARGUMENTS
            if kind == "[":
                return INDICES
            if "<" in between:
                return NOT_READ
            return None
        if ASSIGNMENTS & set(between):
            return ASSIGNMENT
        if {"?", ":", "&&", "||"} & set(between):
            return None
        return OPERANDS

    def check(self):
        """The reports: (path, line, text)."""
        self.find_drawing_functions()
        reports = []
        for number, (path, statements, lines) in enumerate(self.files):
            self.streams = self.streams_of(number)
            for statement in self.every_statement(statements):
                draws = self.draws(statement)
                for i, first in enumerate(draws):
                    for second in draws[i + 1:]:
                        why = self.order_of(first[0], second[0], "top")
                        if why is None:
                            continue
                        source = " ".join(line.strip() for line in lines[first[2] - 1:second[2]])
                        reports.append((path, first[2],
                                        "two draws from a random stream in one expression (%s "
                                        "and %s): %s\n    %s" % (first[1], second[1], why, source)))
        return reports


# What --planted adds to the files: two statements that must be reported.
PLANTED_PATH = "(planted by --planted)"
PLANTED_SOURCE = """
double planted_scale(Rng& planted_stream) {
  return std::ldexp(planted_stream.unit(), planted_stream.range(0, 20));
}
double planted_sum(Rng& planted_stream) {
  return planted_first(planted_stream) + planted_second(planted_stream);
}
"""
PLANTED_REPORTS = [(PLANTED_PATH, 3, ARGUMENTS), (PLANTED_PATH, 6, OPERANDS)]


def sources_of(paths):
    """The files named, and the *.cpp and *.h files of the directories named, in order."""
    files = []
    for path in paths:
        if os.path.isdir(path):
            files += [os.path.join(path, name) for name in sorted(os.listdir(path))
                      if name.endswith((".cpp", ".h")) and os.path.isfile(os.path.join(path, name))]
        else:
            files.append(path)
    return files


def check_files(paths, planted=False):
    checker = Checker()
    paths = sources_of(paths)
    for path in paths:
        try:
            with open(path, encoding="utf-8") as source:
                checker.read(path, source.read())
        except (OSError, UnicodeDecodeError, Unreadable) as error:
            print("%s: cannot be read: %s" % (path, error))
            return 1
    if planted:
        checker.read(PLANTED_PATH, PLANTED_SOURCE)
    reports = checker.check()
    if planted:
        found = [(path, line, text.split("): ", 1)[1].split("\n")[0]) for path, line, text in reports]
        for path, line, text in reports:
            print("%s:%d: %s" % (path, line, text))
        if found == PLANTED_REPORTS:
            print("PASS (negative control): in %d files and two planted statements, the two "
                  "planted statements are reported and nothing else" % len(paths))
            return 0
        print("FAIL (negative control): the reports are not exactly those of the two planted "
              "statements")
        return 1
    for path, line, text in reports:
        print("%s:%d: %s" % (path, line, text))
    statements = sum(1 for _, s, _ in checker.files for _ in checker.every_statement(s))
    draws, streams = 0, set()
    for number, (_, file_statements, _) in enumerate(checker.files):
        checker.streams = checker.streams_of(number)
        streams |= checker.streams
        draws += sum(len(checker.draws(statement))
                     for statement in checker.every_statement(file_statements))
    print("%d files, %d statements, %d draws; streams: %s; functions and lambdas whose body "
          "draws: %s" % (len(paths), statements, draws, ", ".join(sorted(streams)) or "none",
                         ", ".join(sorted(checker.drawing)) or "none"))
    if reports:
        print("FAIL: %d pairs of draws in an order that the compiler chooses, or that this check "
              "cannot read. Write two statements." % len(reports))
        return 1
    if draws == 0:
        print("FAIL: no draw was found in these files: the check read nothing it is about")
        return 1
    print("PASS: no statement makes two draws in an order that the compiler chooses")
    return 0


# ---------------------------------------------------------------------------
# The check on snippets whose verdict is known
# ---------------------------------------------------------------------------

# Declarations in front of every snippet: what the files under test have.
PREAMBLE = """
double double_at(Rng& r, int exponent, int bits);
double draw(Rng& r, const Style& style);
Style draw_style(Rng& r);
void draw_all(Rng& r, Pred pred, const Style& style, double* c);
double short_value(Rng& r, int e) { return std::ldexp(static_cast<double>(1 + 2 * r.below(3)), e); }
struct Driver { std::vector<Rng> rng_; int next(); };
int Driver::next() { return static_cast<int>(rng_[0].below(3)); }
int pick(Rng& r, const int* values, int count);
void extreme_case(Rng& r, Pred pred, int W, int low, std::uint64_t pattern, int anchor, bool mix,
                  double* c);
struct Random { std::uint64_t state; std::uint64_t next(); std::uint64_t below(std::uint64_t n); };
double random_significand(Random& random) {
  return 1.0 + static_cast<double>(random.next() >> 12) * 0x1p-52;
}
"""

# Each must be reported once, with this reason.
MUST_BE_REPORTED = [
    # The line this check was written for (tests/metamorphic_cases.cpp, found in review).
    ("offset[d] = r.range(-2 * sphere.reach, 2 * sphere.reach) * placement.multiple +\n"
     "            r.range(-1, 1);", OPERANDS),
    # The one that two compilers evaluated differently (found by the counts of a CI run).
    ("return double_at(r, r.range(MIN_EXPONENT, MAX_EXPONENT), r.coin() ? 1 : 53);", ARGUMENTS),
    ("const bool same = r.below(3) == r.below(3);", OPERANDS),
    ("const double sum = draw(r, style) - draw(r, style);", OPERANDS),
    ("const double p[2] = {draw(r, style) + r.unit(), 0.0};", OPERANDS),
    ("std::swap(order[r.below(n)], order[r.below(n)]);", ARGUMENTS),
    ("std::printf(\"%d %d\\n\", r.range(0, 9), r.range(0, 9));", ARGUMENTS),
    ("if (r.coin() == r.coin()) return;", OPERANDS),
    ("while (r.below(9) < r.below(9)) count++;", OPERANDS),
    ("for (int i = 0; i < r.below(9) + r.below(2); i++) count++;", OPERANDS),
    # Brackets do not sequence, and a conditional expression inside them does not either.
    ("const int k = (r.coin() ? 1 : 2) * r.range(1, 3);", OPERANDS),
    ("const int k = c ? r.below(2) + r.below(3) : 0;", OPERANDS),
    ("const int k = f(c ? r.below(2) : 0, r.below(3));", ARGUMENTS),
    ("grid[r.below(4), r.below(4)] = 1;", INDICES),
    ("order[r.below(n)] = r.below(n);", ASSIGNMENT),
    ("total[r.below(n)] += c ? r.below(2) : 0;", ASSIGNMENT),
    ("out << r.below(3) << r.below(4);", OPERANDS),
    # In the body of a lambda, and between two calls of a lambda or of a
    # function whose body draws.
    ("auto pick = [&](int kind) { return r.below(4) + r.below(kind); };", OPERANDS),
    ("auto pick = [&]() { return r.below(4); };\nconst int sum = pick() + pick();", OPERANDS),
    ("const int sum = next() - next();", OPERANDS),
    ("const double x = short_value(r, 3) * short_value(r, 4);", OPERANDS),
    # A lambda among the arguments does not hide the others.
    ("visit(r.below(2), [&](int x) { use(x); }, r.below(3));", ARGUMENTS),
    # Not read, hence reported: the comma may be one of a template's arguments.
    ("const int i = r.below(2) + std::max<int, long>(1, r.below(3));", NOT_READ),
    # The statements that stood in tests/test_integer_stage.cpp and in
    # tests/test_input_domain.cpp until this check was run on them: draws in
    # two arguments of one call (in the last of them, in three: three pairs),
    # and a draw on each side of an assignment.
    ("x[i] = r.below(8) == 0 ? 0.0 : std::ldexp(r.with_exponent(0), base + r.range(0, 20));",
     ARGUMENTS),
    ("for (long i = 0; i < budget; i++) run(r.u64(), static_cast<int>(r.below(count)), false);",
     ARGUMENTS),
    ("extreme_case(r, pred, W, r.range(-60, 60), r.u64(), static_cast<int>(r.below(n)),\n"
     "             i % 2 == 1, c);", ARGUMENTS, 3),
    ("c[r.below(NUM_COORDS[p])] = bads[r.below(4)];", ASSIGNMENT),
    ("for (int k = 0; k < repeats; k++) c[r.below(NUM_COORDS[p])] = c[r.below(NUM_COORDS[p])];",
     ASSIGNMENT),
    # Two declarators and a comma operator next to the arguments of a
    # template: not read, hence reported (their order is fixed).
    ("const stage::Int<N> a = random_int<N>(r, headroom), b = random_int<N>(r, headroom);",
     NOT_READ),
    ("test_add_sub<1>(r, 2000), test_add_sub<2>(r, 2000);", NOT_READ),
    # Those of tests/search_filter_extremes.cpp, whose stream is a Random,
    # and of the mutator of the fuzz target (tests/fuzz/fuzz_case.cpp).
    ("const int exponent = kind < 2   ? -54 + static_cast<int>(random.below(3))\n"
     "                     : kind < 3 ? -28 + static_cast<int>(random.below(3))\n"
     "                                : -54 - static_cast<int>(random.below(20)) +\n"
     "                                      static_cast<int>(random.below(47));", OPERANDS),
    ("const std::int64_t steps = static_cast<std::int64_t>(1 + random.below(3))\n"
     "                           << random.below(30);", OPERANDS),
    ("const double product = random_significand(random) * random_significand(random);", OPERANDS),
    ("const std::uint64_t mixed = random.next() ^ random.next();", OPERANDS),
    ("if (r.coin()) return pick(r, PLACES, sizeof PLACES / sizeof *PLACES) + r.range(-2, 2);",
     OPERANDS),
    ("const int edits = 1 + (r.below(4) == 0 ? 1 : 0) + (r.below(16) == 0 ? 1 : 0);", OPERANDS),
    # In the body of a lambda that names its return type, alone and among
    # the arguments of a call, and in a member function of a class that is
    # nested behind an access specifier.
    ("auto pick_two = [&](int kind) -> int { return r.below(4) + r.below(kind); };", OPERANDS),
    ("visit([&](int x) -> double { return r.unit() * r.unit(); });", OPERANDS),
    ("struct Outer {\n private:\n  struct Inner {\n    int a, b;\n"
     "    int both(Rng& q) { return f(q.below(2), q.below(3)); }\n  };\n};", ARGUMENTS),
]

# None of these may be reported: the order is fixed, or one draw excludes the
# other. Most of them are written in the files under test.
MUST_PASS = [
    # The line above as it is written now.
    "const std::int64_t steps = r.range(-2 * sphere.reach, 2 * sphere.reach);\n"
    "const std::int64_t unit = r.range(-1, 1);\n"
    "offset[d] = steps * placement.multiple + unit;",
    "const int exponent = r.range(MIN_EXPONENT, MAX_EXPONENT);\n"
    "const int bits = r.coin() ? 1 : 53;\n"
    "return double_at(r, exponent, bits);",
    "style.bits = r.below(4) == 0 ? r.range(1, 12) : 53;",
    "placement.exponent = r.coin() ? r.range(-60, 60) : r.range(MIN_EXPONENT, MAX_EXPONENT - 53);",
    "const bool negative[3] = {r.coin(), r.coin(), r.coin()};",
    "const int i = r.range(1, 3), j = i + r.range(1, 3);",
    "const double x = short_value(r, r.range(-350, 400)), y = short_value(r, r.range(-350, 400));",
    "t = double_at(r, lowest + r.range(0, 52), 1);",
    "draw_all(r, pred, draw_style(r), one.coords);",
    "thin[r.below(4)](r, one);",
    "if (r.below(4) != 0) t.shift[a] = exact_shift(pred, c, a, r);",
    "for (int a = n - 1; a > 0; a--) std::swap(order[a], order[r.below(a + 1)]);",
    "switch (r.below(4)) {\n  case 0:\n  case 1: return c[r.below(count)];\n"
    "  case 2: return power_in_range(extent, r);\n  default: return 0.0;\n}",
    "const bool both = r.coin() && r.coin(), either = r.coin() || r.coin();",
    "const int k = c ? r.below(2) : d ? r.below(3) : r.below(4);",
    "auto some_scale = [&](int which) { return which == 0 ? top : r.range(bottom, top); };\n"
    "const int k = which < 3 && scalable ? some_scale(which) : 0;",
    "const std::array<int, 3>& point = sphere.points[r.below(sphere.points.size())];",
    "for_each(counts, [&](const Family& family) {\n  Rng rng(seed.value());\n"
    "  family.fn(rng, one);\n  visit(family, one);\n});",
    "do {\n  x = r.below(9);\n} while (x == 4);\nreturn r.coin() ? -x : x;",
    # Text that only looks like two draws.
    "// r.below(2) + r.below(3)\n/* r.below(2) * r.below(3) */\n"
    "std::printf(\"r.below(2) + r.below(3) '\\n\");\nconst char quote = '\"';\n"
    "const int k = r.below(2);",
    "const double big = 0x1.8p+3 + 1'000 + r.unit();",
    # The statements above as they are written now.
    "if (r.below(8) == 0) {\n  x[i] = 0.0;\n  continue;\n}\n"
    "const double significand = r.with_exponent(0);\nconst int exponent = base + r.range(0, 20);\n"
    "x[i] = std::ldexp(significand, exponent);",
    "for (long i = 0; i < budget; i++) {\n  const std::uint64_t pattern = r.u64();\n"
    "  const int anchor = static_cast<int>(r.below(count));\n  run(pattern, anchor, false);\n}",
    "const int low = r.range(-60, 60);\nconst std::uint64_t pattern = r.u64();\n"
    "const int anchor = static_cast<int>(r.below(n));\n"
    "extreme_case(r, pred, W, low, pattern, anchor, i % 2 == 1, c);",
    "const double bad = bads[r.below(4)];\nc[r.below(NUM_COORDS[p])] = bad;",
    "const std::uint64_t from = r.below(NUM_COORDS[p]);\n"
    "const std::uint64_t to = r.below(NUM_COORDS[p]);\nc[to] = c[from];",
    "const stage::Int<N> a = random_int<N>(r, headroom);\n"
    "const stage::Int<N> b = random_int<N>(r, headroom);",
    "test_add_sub<1>(r, 2000);\ntest_add_sub<2>(r, 2000);",
    "const int down = static_cast<int>(random.below(20));\n"
    "const int up = static_cast<int>(random.below(47));\nexponent = -54 - down + up;",
    "const std::int64_t unit = static_cast<std::int64_t>(1 + random.below(3));\n"
    "const std::int64_t steps = unit << random.below(30);",
    "const double size = std::ldexp(largest, exponent) * random_significand(random);\n"
    "coordinate = (random.coin() ? size : -size) + origin;",
    "if (r.coin()) {\n  const int place = pick(r, PLACES, sizeof PLACES / sizeof *PLACES);\n"
    "  return place + r.range(-2, 2);\n}",
    "int edits = 1;\nif (r.below(4) == 0) edits++;\nif (r.below(16) == 0) edits++;",
    # A lambda that names its return type, with one draw, called once; and
    # a nested class behind an access specifier, without a draw.
    "auto table = [&](long g, long first) -> std::uint32_t* {\n"
    "  return base + r.below(g) + first;\n};\nuse(table(3, 4));",
    "struct Outer {\n private:\n  struct Inner {\n    int a, b;\n  };\n  Inner inner;\n};\n"
    "const int k = r.below(2);",
]


def reports_of(snippet):
    checker = Checker()
    checker.read("snippet", PREAMBLE + "void snippet(Rng& r) {\n" + snippet + "\n}\n")
    return [text for _, _, text in checker.check()]


# Several files at once. A name is a stream where it is declared as one and in
# the files that include that file: the `r` of one file is a point in another.
# Each entry: the files, and the reasons of the reports that must be made.
FILES = [
    ({"stream.cpp": "void f(Rng& r) { use(r.below(2)); }\n",
      "points.cpp": "bool same(const double* p, const double* q, const double* r) {\n"
                    "  return orient2d(p, q, r) == shewchuk_orient2d(p, q, r);\n}\n"}, []),
    ({"holder.h": "struct Holder { Rng rng_; int two(); };\n",
      "holder.cpp": "#include \"holder.h\"\n"
                    "int Holder::two() { return first(rng_) + second(rng_); }\n",
      "other.cpp": "int two(int rng_) { return first(rng_) + second(rng_); }\n"}, [OPERANDS]),
    # A function whose body draws is known by its name in every file.
    ({"draws.cpp": "int roll(Rng& r) { return static_cast<int>(r.below(6)); }\n",
      "calls.cpp": "int twice() { return roll() - roll(); }\n"}, [OPERANDS]),
    # The other stream class, Random, and its next(): handed to two calls of
    # a function that is only declared, and drawn from twice.
    ({"search.cpp": "struct Random { std::uint64_t state; std::uint64_t next(); };\n"
                    "double significand(Random& random);\n"
                    "double two(Random& random) {\n"
                    "  return significand(random) * significand(random);\n}\n"
                    "std::uint64_t mixed(Random& random) {\n"
                    "  return random.next() ^ random.next();\n}\n"}, [OPERANDS, OPERANDS]),
]


def self_test():
    failures = 0
    for snippet, reason, *count in MUST_BE_REPORTED:
        try:
            reports = reports_of(snippet)
        except Unreadable as error:
            reports = ["cannot be read: %s" % error]
        if len(reports) != (count[0] if count else 1) or not all(
                (": " + reason + "\n") in report for report in reports):
            failures += 1
            print("NOT REPORTED AS EXPECTED (%s):\n    %s\n  the reports: %s" %
                  (reason, snippet.replace("\n", "\n    "), reports or "none"))
    for files, reasons in FILES:
        checker = Checker()
        for name, text in files.items():
            checker.read(name, text)
        reports = [text for _, _, text in checker.check()]
        if len(reports) != len(reasons) or not all(
                (": " + reason + "\n") in report for reason, report in zip(reasons, reports)):
            failures += 1
            print("NOT AS EXPECTED, the files %s:\n  the reports: %s" %
                  (", ".join(files), reports or "none"))
    for snippet in MUST_PASS:
        try:
            reports = reports_of(snippet)
        except Unreadable as error:
            reports = ["cannot be read: %s" % error]
        if reports:
            failures += 1
            print("REPORTED, AND MUST NOT BE:\n    %s\n  the reports: %s" %
                  (snippet.replace("\n", "\n    "), reports))
    # What it cannot read fails the check; it is not skipped.
    for snippet in ("x = f(r.below(2);", "x = r.below(2)); }", "f(r.below(2); r.below(3));"):
        try:
            reports_of(snippet)
        except Unreadable:
            continue
        failures += 1
        print("READ, AND CANNOT BE:\n    %s" % snippet)
    print("%d snippets that must be reported, %d that must not, 3 that cannot be read, %d sets "
          "of files: %s" %
          (len(MUST_BE_REPORTED), len(MUST_PASS), len(FILES),
           "all as expected" if not failures else "%d NOT as expected" % failures))
    print("PASS" if not failures else "FAIL")
    return 1 if failures else 0


def main(arguments):
    if arguments == ["--self-test"]:
        return self_test()
    planted = arguments[:1] == ["--planted"]
    if planted:
        arguments = arguments[1:]
    if not arguments or any(argument.startswith("-") for argument in arguments):
        print(__doc__)
        return 2
    return check_files(arguments, planted)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
