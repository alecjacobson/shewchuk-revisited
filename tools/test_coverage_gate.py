#!/usr/bin/env python3
"""Self-test of tools/coverage_gate.py: what it makes of llvm-cov's output and
of clang's tokens, and that the comparison with the list fails when it has to.

    tools/test_coverage_gate.py                   # the test coverage.gate_selftest
    tools/test_coverage_gate.py --compile BUILD   # coverage.gate_selftest_compiled
    tools/test_coverage_gate.py --tools CXX LLVM_COV LLVM_PROFDATA [LLVM_CXXFILT]
    tools/test_coverage_gate.py --regenerate BUILD

The subject is a small made-up library, tests/coverage/selftest/src, with one
of everything the gate has a kind of item for: a function that is only
evaluated by the compiler, one that nothing calls, a template of which one
instantiation runs and one does not, a template that nothing instantiates, a
member of a class template that nothing uses, a copy constructor whose copy
the compiler leaves out, two lambdas that nothing calls, two functions of one
name, a macro with a condition, two functions that a macro writes, a line
that stands twice in a function and one that stands in two functions, a part
of a line behind a return. tests/coverage/selftest/uncovered.json is the
list of what its one test does not execute.

Without an argument the input is committed: the output of `llvm-cov export`
for that library (tests/coverage/selftest/sample.export.json) and the tokens
clang prints for it (sample.tokens.txt), both written by LLVM 22, with the
name of the directory replaced by @ROOT@. So the test needs no compiler and
runs in every build. With --compile the library is compiled, run, exported
and its tokens printed with the compiler and the tools of a coverage tree
(-DSHEWCHUK_COVERAGE=ON), and the same checks are made of that output: the
items must be the same whatever version of clang wrote it. That is
registered in a coverage tree only. --tools does the same with a compiler and
tools that are named, without a tree: a way to try another version of clang.
--regenerate writes the committed input again.

What is checked:
  * the pieces: the text of a line without its comment, which lines have code,
    the declaration and the name of a function, llvm-cov's rule for the count
    of a line; the tokens of a text; which braces are the body of a function
    or of a lambda, on a snippet for each form the scan knows;
  * the items of the sample are exactly those of its list, for either
    platform; the functions of one name are told apart by their
    declarations; and the five functions that the compiler makes no code
    for, of which llvm-cov's output says nothing, are items;
  * the comparison FAILS as it must: with an entry removed (an item that is
    not on the list), with an entry for a line that is executed, with an entry
    for the first of two equal lines where the second is meant, with an entry
    whose text is not in the source, with an entry that needs a declaration
    and has none, with an entry of another platform, with an entry that says
    "no code" of a function that has code and one that says "never called"
    of a function that has none; and with llvm-cov's records of a template
    taken away, which is what a template that nothing instantiates looks
    like, the template is reported;
  * a measurement is refused if llvm-cov has counts for a function that the
    scan of the tokens did not find;
  * the list's own checks: an entry without a reason or with an unknown
    category, an item named twice, an unknown key; and the check against the
    sources (`verify`): on copies of the sample's list in which a line, a
    condition, a name or a declaration is no longer what the source has, and
    on copies of the sample's SOURCES in which a listed line is edited in
    its function while the same line still stands in another one;
  * --update: it removes what the measurement does not have and adds what the
    list does not have, without a reason, and the result is then not a valid
    list until the reason is written;
  * what is not a finding: a tool that fails or that warns (llvm-cov, given
    profiles of another build, exits with status 0 and a warning), an empty
    profile, a platform the list was not recorded for and a tree that is no
    coverage tree end the run with exit status 2, not 1. With --compile:
    llvm-cov with the profile of another build of the sample, and
    llvm-profdata with a profile that is cut off.

Exit status: 0 every check passed, 1 not, 2 usage.
"""
import copy
import json
import os
import shutil
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import coverage_gate as gate  # noqa: E402

SAMPLE = os.path.join(gate.ROOT, "tests", "coverage", "selftest")
EXPORT = os.path.join(SAMPLE, "sample.export.json")
TOKENS = os.path.join(SAMPLE, "sample.tokens.txt")

failures = 0
checks = 0


def check(condition, what):
    global failures, checks
    checks += 1
    if not condition:
        failures += 1
        print("FAILED: %s" % what)


def refused(action):
    """The message of the GateError that `action` ends with, or None."""
    try:
        action()
    except gate.GateError as error:
        return str(error)
    return None


def tools_of(arguments):
    """The compiler and the tools of --tools, in the form of a coverage tree."""
    version = subprocess.run([arguments[0], "--version"], check=True, capture_output=True,
                             text=True).stdout.split("\n")[0]
    return {"cxx_compiler": arguments[0], "llvm_cov": arguments[1],
            "llvm_profdata": arguments[2],
            "llvm_cxxfilt": arguments[3] if len(arguments) > 3 else "",
            "cxx_compiler_id": version, "cxx_compiler_version": ""}


def build_sample(tree, source, program):
    subprocess.run(
        [tree["cxx_compiler"], "-std=c++20", "-O1", "-fprofile-instr-generate",
         "-fcoverage-mapping", source, "-o", program], check=True)


def compile_sample(tree, directory):
    """The output of `llvm-cov export` for the sample and the tokens of the
    sample, made with the compiler and the tools of a coverage tree."""
    source = os.path.join(os.path.realpath(SAMPLE), "src", "sample.cpp")
    program = os.path.join(directory, "sample")
    profile = os.path.join(directory, "sample.profraw")
    merged = os.path.join(directory, "sample.profdata")
    build_sample(tree, source, program)
    # (Not the profile file of a measurement this test may be part of.)
    environment = dict(os.environ, LLVM_PROFILE_FILE=profile)
    subprocess.run([program], check=True, env=environment)
    gate.merge_profiles(tree, [profile], merged)
    export = gate.export(tree, merged, [program])
    tokens = gate.tool([tree["cxx_compiler"], "-std=c++20", "-fsyntax-only", "-Xclang",
                        "-dump-tokens", source], "the tokens of the sample",
                       silent=False).stderr
    return export, tokens


def test_tools(tree, directory):
    """With a compiler: what the tools say when their input is not what the
    gate takes it for, and that the gate does not go on with it."""
    profile = os.path.join(directory, "sample.profraw")
    merged = os.path.join(directory, "sample.profdata")
    # The profile of one build, the object of another: a function of the
    # sample is changed and the sample compiled again. llvm-cov answers with
    # exit status 0, a warning, and counts without that function.
    changed = os.path.join(directory, "changed")
    shutil.copytree(SAMPLE, changed)
    source = os.path.join(changed, "src", "sample.cpp")
    with open(source, encoding="utf-8") as handle:
        text = handle.read()
    with open(source, "w", encoding="utf-8") as handle:
        handle.write(text.replace("  int total = 0;\n",
                                  "  int total = 0;\n  if (count > 1000) return -1;\n"))
    program = os.path.join(directory, "sample-changed")
    build_sample(tree, source, program)
    said = refused(lambda: gate.export(tree, merged, [program]))
    check(said is not None and "llvm-cov warns" in said and "--reuse" in said and
          ("mismatched data" in said or "out of date" in said),
          "llvm-cov with the profile of another build is a failure of the tooling: %r" % said)
    # The gate does not rely on that warning (llvm-cov has none if the object
    # is older than the profile and one bit of the function's hash differs):
    # a run records its objects, and its profiles are read with those only.
    tree_of_sample = {"objects": [os.path.join(directory, "sample")]}
    with open(os.path.join(directory, "objects.json"), "w", encoding="utf-8") as handle:
        json.dump(gate.objects_identity(tree_of_sample), handle)
    check(refused(lambda: gate.require_objects_of_the_run(tree_of_sample, directory)) is None,
          "the profiles of a run are read with the objects of the run")
    shutil.copyfile(program, tree_of_sample["objects"][0])
    said = refused(lambda: gate.require_objects_of_the_run(tree_of_sample, directory))
    check(said is not None and "built again" in said,
          "and not with objects that were built again: %r" % said)
    # A profile that is cut off.
    with open(profile, "rb") as handle:
        data = handle.read()
    cut = os.path.join(directory, "cut.profraw")
    with open(cut, "wb") as handle:
        handle.write(data[:len(data) // 2])
    said = refused(lambda: gate.merge_profiles(tree, [cut], os.path.join(directory, "cut.data")))
    check(said is not None and "llvm-profdata" in said,
          "a profile that is cut off is a failure of the tooling: %r" % said)


def load_committed():
    with open(EXPORT, encoding="utf-8") as handle:
        text = handle.read()
    # json.dumps: a Windows path has backslashes, which a JSON string escapes.
    export = json.loads(text.replace("\"@ROOT@", json.dumps(SAMPLE)[:-1]))
    with open(TOKENS, encoding="utf-8") as handle:
        tokens = handle.read().replace("@ROOT@", SAMPLE)
    return export, tokens


def regenerate(build):
    with tempfile.TemporaryDirectory() as directory:
        tree = gate.load_tree(build)
        export, tokens = compile_sample(tree, directory)
    root = os.path.realpath(SAMPLE)
    data = export["data"][0]
    for entry in data["files"]:
        entry["filename"] = entry["filename"].replace(root, "@ROOT@")
        entry.pop("expansions", None)   # not read, and most of the size
    for function in data["functions"]:
        function["filenames"] = [name.replace(root, "@ROOT@") for name in function["filenames"]]
    text = json.dumps(export, indent=1, sort_keys=True)
    # Only the tokens of the sample's own files: it includes no other.
    tokens = "\n".join(line.replace(root, "@ROOT@") for line in tokens.split("\n")
                       if "Loc=<" in line)
    for written in (text, tokens):
        if (os.path.realpath(gate.ROOT) in written or os.path.expanduser("~") in written or
                gate.ROOT in written):
            raise SystemExit("the output still names a directory of this machine")
    with open(EXPORT, "w", encoding="utf-8") as handle:
        handle.write(text + "\n")
    with open(TOKENS, "w", encoding="utf-8") as handle:
        handle.write(tokens + "\n")
    print("wrote %s (%d bytes) and %s (%d bytes; %s %s)" % (
        os.path.relpath(EXPORT, gate.ROOT), len(text), os.path.relpath(TOKENS, gate.ROOT),
        len(tokens), tree["cxx_compiler_id"], tree["cxx_compiler_version"]))


def simple_demangle(symbols):
    """The symbols the sample's list names, for a run without llvm-cxxfilt:
    the committed output has the symbols as the compiler wrote them."""
    names = {"_ZN6sample6scaledILi1EEEii": "int sample::scaled<1>(int)",
             "_ZN6sample6scaledILi2EEEii": "int sample::scaled<2>(int)",
             "_ZN6sample5sevenEv": "sample::seven()",
             "_ZN6sample5eightEv": "sample::eight()"}
    return [names.get(symbol, symbol) for symbol in symbols]


def test_text():
    check(gate.code_text("  x = 1;   // a comment") == "x = 1;", "a trailing comment is dropped")
    check(gate.code_text('  f("// no comment");') == 'f("// no comment");',
          "a // in a string is not a comment")
    check(gate.code_text("  if (a) {      \\") == "if (a) {", "a line continuation is dropped")
    for text, expected in (("x = 1;", True), ("}", False), ("} else {", False), ("{", False),
                           ("", False), ("* a comment line", False), ("/* a comment */", False),
                           ("*p = 1;", True), ("});", False), ("else", False),
                           ("return 0;", True), ("#else", True)):
        check(gate.has_code(text) == expected, "has_code(%r) is %s" % (text, expected))
    for declaration, name in (
            ("constexpr int larger(int a, int b) noexcept", "larger"),
            ("template <int N> SHEWCHUK_INTEGER_STAGE_INLINE Int<N> add(const Int<N>& a, "
             "const Int<N>& b) noexcept", "add"),
            ("static SHEWCHUK_INTEGER_STAGE_INLINE auto is(Kind kind, int W, const Value& "
             "value) noexcept -> decltype(bounded(kind, limbs(W), W, value))", "is"),
            ("SHEWCHUK_INTEGER_STAGE_INLINE explicit Var(int limbs) noexcept : n(limbs)", "Var"),
            ("SHEWCHUK_ALIGNED_ENTRY double shewchuk_orient2d(const double *pa, const double "
             "*pb, const double *pc)", "shewchuk_orient2d"),
            ("template <class... Squares> SHEWCHUK_GUARD_INLINE bool holds_for_squares(Guard "
             "g, double errbound, Squares... squares) noexcept", "holds_for_squares")):
        check(gate.name_of_declaration(declaration) == name,
              "the name of `%s` is %s" % (declaration, name))
    check(gate.normalize_symbol(
        "predicates.cpp:shewchuk::detail::(anonymous namespace)::integer_stage::load_bits("
        "double const*, int, unsigned long long*)") ==
        "integer_stage::load_bits(double const*, int, uint64*)",
        "a symbol is written without its file and namespaces")
    check(gate.normalize_symbol("f(unsigned long)") == gate.normalize_symbol(
        "f(unsigned long long)"), "the two names of the 64-bit unsigned type are one")


def test_line_counts():
    # [line, column, count, has count, is region entry, is gap]
    segments = [
        [1, 1, 5, True, True, False],     # a region from 1:1 ...
        [3, 3, 0, True, True, False],     # ... with a region that is never executed in it
        [4, 4, 5, True, False, False],    # ... which ends on line 4
        [6, 1, 0, False, True, False],    # a skipped region (a comment)
        [7, 1, 5, True, False, False],
        [8, 2, 0, False, False, False],   # the end of the function
    ]
    counts = gate.line_counts(segments)
    # Line 4 has the count of the region that reaches into it (no region
    # starts there); line 6 starts a skipped region; line 7 follows it with
    # no region of its own that starts there, so it has no count either.
    check(counts == {1: 5, 2: 5, 3: 5, 4: 0, 5: 5, 8: 5},
          "llvm-cov's rule for the count of a line: %r" % counts)
    # A line counts by the largest count of the regions that start on it.
    segments = [[1, 1, 0, True, True, False], [2, 5, 3, True, True, False],
                [2, 9, 0, True, False, False], [3, 1, 0, False, False, False]]
    check(gate.line_counts(segments) == {1: 0, 2: 3, 3: 0},
          "a line with a region that is executed is executed")
    check(gate.line_counts([]) == {}, "no segments, no lines")
    # The start of a skipped region, and behind it a region with a count that
    # starts on the same line: an `if constexpr`. The line has a count.
    segments = [[1, 1, 7, True, True, False], [2, 3, 0, False, True, False],
                [2, 25, 4, True, True, False], [3, 5, 7, True, False, False],
                [4, 1, 0, False, False, False]]
    check(gate.line_counts(segments) == {1: 7, 2: 7, 3: 4, 4: 7},
          "a region with a count that starts behind a skipped one: %r"
          % gate.line_counts(segments))


def bodies_of_text(text):
    return gate.function_bodies(gate.tokens_of_text(text, "text"))


def test_tokens():
    def kinds(text):
        return [token[0] for token in gate.tokens_of_text(text, "text")]

    check(kinds("a = '{'; // {\n/* { */ b = \"}{\"; c = R\"x({)x\";") ==
          ["identifier", "equal", "char_constant", "semi", "identifier", "equal",
           "string_literal", "semi", "identifier", "equal", "string_literal", "semi"],
          "a brace in a comment, a string or a character is no token: %r"
          % kinds("a = '{'; // {\n/* { */ b = \"}{\"; c = R\"x({)x\";"))
    check(kinds("#define M(x) \\\n  if (x) { \\\n  }\nint y;") == ["int", "identifier", "semi"],
          "the lines of a macro's definition are no tokens")
    check(kinds("#if A\nx\n# elif B\ny\n#else\nz\n#endif") ==
          ["#if", "identifier", "#else", "identifier", "#else", "identifier", "#endif"],
          "the conditionals of the preprocessor are tokens")
    check(kinds("x = 1'000 + 0x1p-3 + 1e+5;") ==
          ["identifier", "equal", "numeric_constant", "punctuation", "numeric_constant",
           "punctuation", "numeric_constant", "semi"], "numbers are one token each")
    check(kinds("a <= b == c >> d -> e :: f") ==
          ["identifier", "punctuation", "identifier", "punctuation", "identifier",
           "greatergreater", "identifier", "arrow", "identifier", "coloncolon", "identifier"],
          "an operator of two characters is one token, and `<=` and `==` are no `=`")
    tokens = gate.tokens_of_text("int a;\n  /* two\n lines */ int f() {\n}", "text")
    check([(token[1], token[3], token[4]) for token in tokens[3:]] ==
          [("int", 3, 11), ("f", 3, 15), ("(", 3, 16), (")", 3, 17), ("{", 3, 19), ("}", 4, 1)],
          "a token has its line and its column: %r" % (tokens[3:],))
    dumped = gate.tokens_of_dump(
        "identifier 'scale'\t [LeadingSpace]\tLoc=</r/src/a.h:838:36>\n"
        "l_brace '{'\t [LeadingSpace]\tLoc=</r/src/a.h:70:1 <Spelling=/r/src/b.h:68:21>>\n"
        "In file included from x: a warning\n"
        "eof ''\t\tLoc=<<invalid loc>>\n",
        lambda name: name[3:] if name.startswith("/r/") else None)
    check(dumped == [("identifier", "scale", "src/a.h", 838, 36, None),
                     ("l_brace", "{", "src/a.h", 70, 1, ("src/b.h", 68, 21)),
                     ("eof", "", None, 0, 0, None)],
          "the tokens clang prints, with where a macro spells them: %r" % (dumped,))


def test_function_bodies():
    """Which braces are the body of a function or of a lambda: (line, column,
    a template or in one, a lambda) of each, on text without a compiler."""
    def found(text):
        return [(body.line, body.column, body.templated, body.introducer is not None)
                for body in bodies_of_text(text)]

    cases = (
        ("a function in a namespace", "namespace a {\nint f() { return 1; }\n}",
         [(2, 9, False, False)]),
        ("in a linkage specification", "extern \"C\" {\nint f() { return 1; }\n}",
         [(2, 9, False, False)]),
        ("a member function", "struct S {\n  int v;\n  int get() const { return v; }\n};",
         [(3, 19, False, False)]),
        ("a member of a class template",
         "template <int N>\nstruct S {\n  int f() { return N; }\n};", [(3, 11, True, False)]),
        ("a member of a class in a class template",
         "template <int N> struct O { struct I { int f() { return N; } }; };",
         [(1, 48, True, False)]),
        ("a function template", "template <class T>\nT f(T x) { return x; }",
         [(2, 10, True, False)]),
        ("a template with a default that is an expression",
         "template <int N = (1 > 0)> int f() { return N; }", [(1, 36, True, False)]),
        ("an enumeration and two initializers are no bodies",
         "enum class E { a, b };\nint t[2] = {1, 2};\nint u{3};\nG g{f(1), 2};", []),
        ("an unnamed struct with an initializer",
         "static const struct { int a; } table[] = {{1}, {2}};", []),
        ("constructors, with an initializer in parentheses and one in braces",
         "struct S {\n  int a;\n  S() : a(1) {}\n  S(int x) : a{x} {}\n};",
         [(3, 14, False, False), (4, 19, False, False)]),
        ("a constructor outside its class", "X::X() : a(1), b{2} {\n}", [(1, 21, False, False)]),
        ("a base class that is a template, initialized with braces",
         "struct D : B<int> {\n  D() : B<int>{1} {}\n};", [(2, 19, False, False)]),
        ("operators",
         "struct S {\n  bool operator==(const S&) const { return true; }\n"
         "  S& operator=(const S&) { return *this; }\n"
         "  int operator()(int x) const { return x; }\n"
         "  operator bool() const { return true; }\n};",
         [(2, 35, False, False), (3, 26, False, False), (4, 31, False, False),
          (5, 25, False, False)]),
        ("a trailing return type", "auto f() -> int { return 1; }", [(1, 17, False, False)]),
        ("a function that is a try block",
         "int f() try { return 1; } catch (...) { return 2; }", [(1, 13, False, False)]),
        ("specifiers with parentheses",
         "__attribute__((always_inline)) inline int f() noexcept(true) { return 1; }\n"
         "alignas(8) int x;\nint g() noexcept(noexcept(f())) { return 2; }",
         [(1, 62, False, False), (3, 33, False, False)]),
        ("a pointer to a function is no function",
         "using F = int (*)(int);\nint apply(F f) { return f(1); }", [(2, 16, False, False)]),
        ("a function that names its return type with `struct`",
         "struct S f() { return S(); }", [(1, 14, False, False)]),
        ("a class with an attribute that is a macro",
         "struct ALIGNED(8) S {\n  int f() { return 1; }\n};", [(2, 11, False, False)]),
        ("a lambda at namespace scope", "auto f = [](int x) { return x; };",
         [(1, 20, True, True)]),
        ("a generic lambda with template parameters",
         "auto f = []<class T>(T x) -> T { return x; };", [(1, 32, True, True)]),
        ("a lambda in a function; a subscript and an initializer are none",
         "int g() {\n  auto a = [&](int x) { return x; };\n  int v[2] = {1, 2};\n"
         "  return v[0] + a(1);\n}", [(1, 9, False, False), (2, 23, True, True)]),
        ("a lambda that is an argument, without parameters",
         "int g() {\n  return call([] { return 1; });\n}",
         [(1, 9, False, False), (2, 18, True, True)]),
        ("an attribute is no lambda",
         "[[nodiscard]] int f() { return 1; }\nint g() {\n  [[maybe_unused]] int x = 0;\n"
         "  if (x) [[likely]] { return 1; }\n  return 0;\n}",
         [(1, 23, False, False), (2, 9, False, False)]),
        ("a block that both branches of an #if open",
         "int f(int x) {\n#if A\n  if (x > 1) {\n#else\n  if (x > 2) {\n#endif\n"
         "    return 1;\n  }\n  return 0;\n}\nint g() { return 2; }",
         [(1, 14, False, False), (11, 9, False, False)]),
        ("a function in each branch of an #if",
         "#ifdef A\nint f() { return 1; }\n#elif B\nint f() { return 2; }\n#else\n"
         "int f() {\n  return 3;\n}\n#endif\nint g() { return 0; }",
         [(2, 9, False, False), (4, 9, False, False), (6, 9, False, False),
          (10, 9, False, False)]),
        ("an access specifier is not part of a declaration",
         "class C {\n public:\n  int f() { return 1; }\n private:\n  int v = {};\n};",
         [(3, 11, False, False)]),
        ("a macro that writes a body is not read; the text behind it is",
         "#define DEFINE(name) \\\n  int name() { return 1; }\nDEFINE(one)\n"
         "int two() { return 2; }", [(4, 11, False, False)]),
    )
    for what, text, expected in cases:
        said = refused(lambda: found(text))
        check(said is None and found(text) == expected,
              "the bodies of: %s: %r" % (what, said or found(text)))
    body = bodies_of_text("int f() {\n  if (x) {\n  }\n}  ")[0]
    check((body.line, body.column, body.end) == (1, 9, (4, 1)),
          "a body ends at the brace that closes it")
    for what, text in (("a block that is not closed", "int f() {\n"),
                       ("a brace that closes nothing", "int f() { }\n}\n"),
                       ("an #else without #if", "#else\n")):
        check(refused(lambda: bodies_of_text(text)) is not None,
              "text that the scan cannot follow is refused: %s" % what)


def bodies_of(tokens):
    relative_of = gate.relative_to(SAMPLE)
    return [body for body in gate.function_bodies(gate.tokens_of_dump(tokens, relative_of))
            if body.file]


def test_sample(export, tokens, demangle, label):
    bodies = bodies_of(tokens)
    measurement = gate.Measurement(export, SAMPLE, bodies, demangle)
    measured = measurement.items()
    document = gate.load_list(os.path.join(SAMPLE, "uncovered.json"))
    check(gate.check_list(document) == [], "%s: the sample's list is well formed: %r"
          % (label, gate.check_list(document)))
    check(gate.check_against_sources(document, SAMPLE) == [],
          "%s: the sample's list names text of the sample: %r"
          % (label, gate.check_against_sources(document, SAMPLE)))
    for platform in gate.PLATFORMS:
        unlisted, stale = gate.compare(document, measured, platform)
        check(not unlisted and not stale,
              "%s, %s: the items of the sample are those of its list; not on the list: %r; "
              "not measured: %r" % (label, platform, [item for item, _ in unlisted],
                                    [item for _, item in stale]))
    kinds = sorted(gate.kind_of(item) for item, _ in measured)
    check(kinds == ["branch"] * 7 + ["instantiation"] * 2 + ["lines"] * 4 +
          ["not_called"] * 2 + ["not_compiled"] * 5 + ["region"],
          "%s: 21 items, of every kind: %r" % (label, kinds))
    check(list(measurement.reported_only) == ["include/sample_api.h"],
          "%s: a file outside src/ is reported and has no items" % label)
    check(all(item["file"].startswith("src/") for item, _ in measured),
          "%s: every item is in src/" % label)
    pick = [f for f in measurement.functions.values() if f.name == "pick"]
    check(len(pick) == 2 and all(f.ambiguous for f in pick) and
          sorted(f.declaration for f in pick) ==
          ["inline int pick(int a)", "inline int pick(int a, int b)"],
          "%s: two functions of one name are told apart by their declarations" % label)
    partly = measurement.partly_executed()
    check(partly == [], "%s: no outcome in one instantiation only: %r" % (label, partly))
    instantiations = measurement.instantiations()
    check([(entry["function"], entry["executed"], entry["never_executed"])
           for entry in instantiations] ==
          [("scaled", 1, ["int sample::scaled<2>(int)"]), ("name", 1, ["sample::eight()"])],
          "%s: a template of which one of two instantiations runs, and a macro of which one "
          "of two functions runs: %r" % (label, instantiations))

    # --- The functions that the compiler makes no code for ------------------
    # llvm-cov's output has no record of them and no count for their lines:
    # only the scan of the tokens knows that they exist.
    without_code = sorted((key[0], key[1], function.declaration)
                          for key, function in measurement.functions.items()
                          if not function.records)
    check(without_code == [
        ("src/sample.cpp", 51, "auto thrice = [](int y)"),
        ("src/sample.cpp", 52, "auto next = [](auto y)"),
        ("src/sample.h", 39, "template <int N> inline int never_instantiated(int x)"),
        ("src/sample.h", 50, "Box(const Box& other) : value(other.value)"),
        ("src/sample.h", 52, "int unused() const")],
        "%s: a template that nothing instantiates, an unused member and an elided copy of a "
        "class template and two lambdas that nothing calls have no code: %r"
        % (label, without_code))
    check(all(measurement.counts[relative].get(line) is None
              for relative, line in (("src/sample.h", 40), ("src/sample.h", 50),
                                     ("src/sample.h", 53))),
          "%s: llvm-cov has no count for the lines of a function without code" % label)
    check(measurement.counts["src/sample.cpp"].get(51, 0) > 0,
          "%s: and the line of a lambda that nothing calls has the count of the function "
          "around it" % label)
    check(sum(1 for function in measurement.functions.values() if function.records) ==
          len(measurement.functions) - 5 and len(measurement.functions) == 23,
          "%s: 23 function bodies in src/, 18 with code: %d, %d"
          % (label, len(measurement.functions),
             sum(1 for function in measurement.functions.values() if function.records)))
    # The same bodies without a compiler, from the text (what `verify` reads):
    # all but the two that a macro writes.
    from_text = sorted(
        (relative, function.start, function.end, function.templated, function.is_lambda)
        for relative in ("src/sample.cpp", "src/sample.h")
        for function in gate.Source(SAMPLE, relative).functions())
    from_clang = sorted((body.file, (body.line, body.column), body.end, body.templated,
                         body.introducer is not None)
                        for body in bodies if body.file.startswith("src/") and not body.spelled)
    check(from_text == from_clang and len(from_text) == 22 and
          sum(1 for body in bodies if body.spelled) == 2,
          "%s: the scan finds the same bodies in the text as in clang's tokens: %r / %r"
          % (label, from_text, from_clang))

    # A measurement is refused if llvm-cov has counts for a function that the
    # scan did not find: then a body without counts could be missed as well.
    said = refused(lambda: gate.Measurement(
        export, SAMPLE, [body for body in bodies if (body.file, body.line) !=
                         ("src/sample.cpp", 37)], demangle))
    check(said is not None and "src/sample.cpp:37:19" in said and "negate" in said,
          "%s: llvm-cov counts a function that the scan did not find: refused: %r"
          % (label, said))

    # --- The comparison fails as it must ---------------------------------
    platform = gate.PLATFORMS[0]
    for entry in document["entries"]:
        without = copy.deepcopy(document)
        without["entries"] = [e for e in without["entries"] if e["id"] != entry["id"]]
        unlisted, stale = gate.compare(without, measured, platform)
        check(not stale and sorted(gate.item_key(item) for item, _ in unlisted) ==
              sorted(gate.item_key(item) for item in entry["items"]),
              "%s: without the entry %s its items, and only they, are not on the list"
              % (label, entry["id"]))

    def with_entry(item, **more):
        changed = copy.deepcopy(document)
        entry = {"id": "control", "category": "defensive",
                 "reason": "A control of the self-test, not a reason.", "items": [item]}
        entry.update(more)
        changed["entries"].append(entry)
        return gate.compare(changed, measured, platform)

    executed = {"file": "src/sample.cpp", "function": "accumulate",
                "lines": ["total += values[i];"]}
    unlisted, stale = with_entry(executed)
    check(not unlisted and [item for _, item in stale] == [executed] and
          measurement.locate(executed)[1].startswith("executed: line 18"),
          "%s: an entry for a line that is executed is reported, with its count: %r"
          % (label, measurement.locate(executed)))
    check(measurement.places(executed) == [("src/sample.cpp", 18)],
          "%s: the place of that line, for the tests that execute it" % label)

    first = {"file": "src/sample.cpp", "function": "accumulate",
             "lines": ["total -= values[i];"], "occurrence": 1}
    unlisted, stale = with_entry(first)
    check(not unlisted and [item for _, item in stale] == [first] and
          measurement.locate(first)[1].startswith("executed: line 13"),
          "%s: of two equal lines the first is executed and the second is the item: %r"
          % (label, measurement.locate(first)))
    unnumbered = {"file": "src/sample.cpp", "function": "accumulate",
                  "lines": ["total -= values[i];"]}
    check("needs \"occurrence\"" in measurement.locate(unnumbered)[1],
          "%s: equal lines without an occurrence are refused: %r"
          % (label, measurement.locate(unnumbered)))

    gone = {"file": "src/sample.cpp", "function": "accumulate", "lines": ["total *= values[i];"]}
    unlisted, stale = with_entry(gone)
    check(not unlisted and len(stale) == 1 and measurement.locate(gone)[0] is None,
          "%s: an entry whose text is not in the function is reported: %r"
          % (label, measurement.locate(gone)))

    # The line stands in negate() and in magnitude(); in negate() it is executed.
    elsewhere = {"file": "src/sample.cpp", "function": "negate", "lines": ["return -x;"]}
    unlisted, stale = with_entry(elsewhere)
    check(not unlisted and [item for _, item in stale] == [elsewhere] and
          measurement.locate(elsewhere)[1].startswith("executed: line 38"),
          "%s: a line is looked for in the function the entry names: %r"
          % (label, measurement.locate(elsewhere)))

    taken = {"file": "src/sample.cpp", "function": "accumulate", "branch": "values[i] < 0",
             "never": "true"}
    unlisted, stale = with_entry(taken)
    check(len(stale) == 1 and "true 1 times, false 2 times" in measurement.locate(taken)[1],
          "%s: an entry for an outcome that occurs is reported, with the counts: %r"
          % (label, measurement.locate(taken)))

    called = {"file": "src/sample.cpp", "function": "clamp", "not_called": True}
    unlisted, stale = with_entry(called)
    check(len(stale) == 1 and measurement.locate(called)[1].startswith("it is entered"),
          "%s: an entry for a function that is called is reported: %r"
          % (label, measurement.locate(called)))

    compiled = {"file": "src/sample.cpp", "function": "never_called", "not_compiled": True}
    changed = copy.deepcopy(document)
    for entry in changed["entries"]:
        if entry["id"] == "sample.never_called":
            entry["items"] = [compiled]
    unlisted, stale = gate.compare(changed, measured, platform)
    check([item for _, item in stale] == [compiled] and len(unlisted) == 1 and
          unlisted[0][0].get("not_called") and
          measurement.locate(compiled)[1] == "the compiler makes code for it, and it is not "
          "entered",
          "%s: an entry that says \"no code\" of a function that has code and is never called "
          "is reported: %r" % (label, measurement.locate(compiled)))

    no_code = {"file": "src/sample.h", "function": "unused", "not_called": True}
    changed = copy.deepcopy(document)
    for entry in changed["entries"]:
        entry["items"] = [no_code if item.get("function") == "unused" else item
                          for item in entry["items"]]
    unlisted, stale = gate.compare(changed, measured, platform)
    check([item for _, item in stale] == [no_code] and len(unlisted) == 1 and
          unlisted[0][0].get("not_compiled") and
          measurement.locate(no_code)[1].startswith("the compiler makes no code for it"),
          "%s: an entry that says \"never called\" of a function without code is reported: %r"
          % (label, measurement.locate(no_code)))

    written = {"file": "src/sample.h", "macro": "SAMPLE_CONSTANT",
               "instantiation": "sample::eight()"}
    check(measurement.locate(written) == (67, "it is not entered") and
          "sample::seven()" in measurement.locate(dict(written, not_called=True))[1],
          "%s: a function that a macro writes is found by the macro: %r"
          % (label, measurement.locate(written)))

    unsigned = {"file": "src/sample.h", "function": "pick", "lines": ["return a;"]}
    unlisted, stale = with_entry(unsigned)
    check(len(stale) == 1 and "needs \"signature\"" in measurement.locate(unsigned)[1],
          "%s: a function of two needs its declaration: %r"
          % (label, measurement.locate(unsigned)))

    elsewhere = copy.deepcopy(document)
    elsewhere["entries"][0]["platforms"] = [gate.PLATFORMS[1]]
    unlisted, stale = gate.compare(elsewhere, measured, gate.PLATFORMS[0])
    check(not stale and len(unlisted) == len(document["entries"][0]["items"]),
          "%s: an entry of another platform does not hold here" % label)
    unlisted, stale = gate.compare(elsewhere, measured, gate.PLATFORMS[1])
    check(not stale and not unlisted, "%s: and it holds there" % label)

    # A template that nothing instantiates any more: llvm-cov's output
    # without the records of scaled(). Nothing of that output says that the
    # function exists, and the gate reports it.
    blind = {"data": [dict(export["data"][0], functions=[
        record for record in export["data"][0]["functions"] if "scaled" not in record["name"]])]}
    removed = len(export["data"][0]["functions"]) - len(blind["data"][0]["functions"])
    unlisted, stale = gate.compare(
        document, gate.Measurement(blind, SAMPLE, bodies, demangle).items(), platform)
    check(removed == 2 and [item for item, _ in unlisted] ==
          [{"file": "src/sample.h", "function": "scaled", "not_compiled": True}] and
          sorted(gate.kind_of(item) for _, item in stale) == ["branch", "instantiation"],
          "%s: a template whose records are gone from llvm-cov's output is reported as a "
          "function without code: %r, %r" % (label, [item for item, _ in unlisted],
                                             [item for _, item in stale]))

    # --- --update ----------------------------------------------------------
    changed = copy.deepcopy(document)
    removed = changed["entries"].pop(1)
    changed["entries"].append({"id": "stale", "category": "defensive",
                               "reason": "A control of the self-test, not a reason.",
                               "items": [executed, gone]})
    changed["entries"][0]["items"].append(taken)
    updated = gate.updated_list(changed, measured, platform, measurement.locate)
    ids = [entry["id"] for entry in updated["entries"]]
    check("stale" not in ids and len(updated["entries"]) == len(document["entries"]),
          "%s: --update drops an entry that names nothing any more: %r" % (label, ids))
    check(updated["entries"][0]["items"] == document["entries"][0]["items"],
          "%s: --update drops the one item of an entry that is executed" % label)
    new = [entry for entry in updated["entries"] if entry["id"].startswith("new.")]
    check(len(new) == 1 and new[0]["items"] == removed["items"] and new[0]["category"] == "" and
          new[0]["reason"] == "", "%s: --update adds what is not on the list, without a "
          "reason: %r" % (label, new))
    errors = gate.check_list(updated)
    check(len(errors) == 2 and all(new[0]["id"] in error for error in errors),
          "%s: the list --update wrote is not valid until the reason is written: %r"
          % (label, errors))
    new[0]["category"], new[0]["reason"] = removed["category"], removed["reason"]
    unlisted, stale = gate.compare(updated, measured, platform)
    check(gate.check_list(updated) == [] and not unlisted and not stale,
          "%s: with the reason written the updated list is the measurement" % label)
    check(json.loads(gate.format_list(updated)) == updated,
          "%s: the list as text is the list" % label)


def test_list_checks():
    document = gate.load_list(os.path.join(SAMPLE, "uncovered.json"))

    def errors_of(change):
        changed = copy.deepcopy(document)
        change(changed)
        return gate.check_list(changed)

    def no_reason(d):
        d["entries"][0]["reason"] = ""

    def short_reason(d):
        d["entries"][0]["reason"] = "TODO"

    def no_category(d):
        d["entries"][0]["category"] = "tested"

    def twice(d):
        d["entries"][1]["items"].append(copy.deepcopy(d["entries"][0]["items"][0]))

    def unknown_key(d):
        d["entries"][0]["items"][0]["line"] = 15

    def no_items(d):
        d["entries"][0]["items"] = []

    def same_id(d):
        d["entries"][1]["id"] = d["entries"][0]["id"]

    def platform(d):
        d["entries"][0]["platforms"] = ["linux"]

    def top_level(d):
        d["entrys"] = []

    def excluded(d):
        d["excluded_tests"] = [{"test": "library.symbols"}]

    def branch_without_outcome(d):
        del d["entries"][0]["items"][0]["never"]

    def two_kinds(d):
        d["entries"][1]["items"][0]["not_compiled"] = True

    def no_code_of_nothing(d):
        d["entries"][1]["items"][0] = {"file": "src/sample.cpp", "not_compiled": True}

    for change in (no_reason, short_reason, no_category, twice, unknown_key, no_items, same_id,
                   platform, top_level, excluded, branch_without_outcome, two_kinds,
                   no_code_of_nothing):
        check(len(errors_of(change)) >= 1, "the list's check sees: %s" % change.__name__)
    check(errors_of(lambda d: None) == [], "and passes the list as it is")

    # The check of coverage.list (`verify`) against the sources: it passes the
    # sample's list, and it fails for a copy in which the text of one line, of
    # one condition or of one function name is no longer the text of the
    # source. (On the sample and not on the project's own list: whether that
    # one names the project's sources is the subject of coverage.list.)
    check(gate.check_against_sources(document, SAMPLE) == [],
          "the sample's list names text of the sample")

    def problems_of(change):
        changed = copy.deepcopy(document)
        change(changed)
        return gate.check_against_sources(changed, SAMPLE)

    def entry_of(d, name):
        return next(entry for entry in d["entries"] if entry["id"] == name)

    def edited_line(d):
        entry_of(d, "sample.pick.first")["items"][1]["lines"][0] = "return a + 1;"

    def edited_condition(d):
        entry_of(d, "sample.pick.first")["items"][0]["branch"] = "a >= b"

    def renamed_function(d):
        entry_of(d, "sample.never_called")["items"][0]["function"] = "never_called_renamed"

    def edited_declaration(d):
        for item in entry_of(d, "sample.pick.first")["items"]:
            item["signature"] = "inline int pick(int a, int b, int c)"

    def no_such_macro(d):
        for item in entry_of(d, "sample.clamp")["items"]:
            item["macro"] = "SAMPLE_CLIP"

    def second_of_one(d):
        entry_of(d, "sample.pick.first")["items"][1]["occurrence"] = 2

    def not_a_source(d):
        entry_of(d, "sample.never_called")["items"][0]["file"] = "include/sample_api.h"

    def compile_time_but_not_constexpr(d):
        entry_of(d, "sample.never_called")["category"] = "compile-time"

    def compile_time_but_not_a_function(d):
        entry_of(d, "sample.accumulate.large")["category"] = "compile-time"

    # The text stands in the file, in another function than the entry says:
    # the line `return -x;` in negate(), the condition in sample_run().
    def line_of_another_function(d):
        entry_of(d, "sample.magnitude.negative")["items"][1]["function"] = "after_return"

    def condition_of_another_function(d):
        entry_of(d, "sample.sample_run.large")["items"][0]["function"] = "main"

    def line_outside_the_macro(d):
        entry_of(d, "sample.clamp")["items"][1]["lines"] = ["return b;"]

    def no_code_but_not_a_template(d):
        entry_of(d, "sample.never_called")["items"][0] = {
            "file": "src/sample.cpp", "function": "never_called", "not_compiled": True}

    def no_code_of_the_other_constructor(d):
        entry_of(d, "sample.templates")["items"][1]["signature"] = "Box(Box&& other)"

    for change, count in ((edited_line, 1), (edited_condition, 1), (renamed_function, 1),
                          (edited_declaration, 2), (no_such_macro, 2), (second_of_one, 1),
                          (not_a_source, 1), (compile_time_but_not_constexpr, 1),
                          (compile_time_but_not_a_function, 2), (line_of_another_function, 1),
                          (condition_of_another_function, 1), (line_outside_the_macro, 1),
                          (no_code_but_not_a_template, 1),
                          (no_code_of_the_other_constructor, 1)):
        problems = problems_of(change)
        check(len(problems) == count, "the check against the sources sees: %s (%d): %r"
              % (change.__name__, count, problems))

    # The same check on copies of the sample's SOURCES, the list as it is: an
    # edit of a listed line in its function is seen although the same line
    # still stands elsewhere in the file, and an edit of that other line is
    # nothing the list is about.
    def problems_with(relative, old, new, occurrence, of):
        """The check on a copy of the sample in which the `occurrence`-th of
        the `of` places where `old` stands in a file reads `new`."""
        with tempfile.TemporaryDirectory() as directory:
            root = os.path.join(directory, "selftest")
            shutil.copytree(SAMPLE, root)
            path = os.path.join(root, relative)
            with open(path, encoding="utf-8") as handle:
                parts = handle.read().split(old)
            check(len(parts) == of + 1, "`%s` stands %d times in %s" % (old, of, relative))
            with open(path, "w", encoding="utf-8") as handle:
                handle.write(old.join(parts[:occurrence]) + new + old.join(parts[occurrence:]))
            return gate.check_against_sources(document, root)

    # `return -x;` stands in a comment, in negate() and in magnitude().
    problems = problems_with("src/sample.cpp", "return -x;", "return 0 - x;", 3, 3)
    check(len(problems) == 1 and "sample.magnitude.negative" in problems[0] and
          "magnitude() of src/sample.cpp has no such lines" in problems[0],
          "a listed line edited in its function, while another function has the same line, "
          "is seen: %r" % problems)
    problems = problems_with("src/sample.cpp", "return -x;", "return 0 - x;", 2, 3)
    check(problems == [], "and the edit of that other line is not: %r" % problems)
    # `total -= values[i];` stands in a comment and twice in accumulate().
    problems = problems_with("src/sample.cpp", "total -= values[i];", "total += 0;", 3, 3)
    check(len(problems) == 1 and "occurrence 2" in problems[0],
          "the second of two equal lines of one function edited: %r" % problems)
    problems = problems_with("src/sample.cpp", "x < 0", "x <= 0", 1, 1)
    check(len(problems) == 1 and "has no text `x < 0`" in problems[0],
          "a listed condition edited: %r" % problems)


def test_not_a_finding():
    """What ends a run as a failure of the tooling (GateError; exit status 2)
    and not as a difference between the list and the measurement."""
    python = sys.executable
    said = refused(lambda: gate.tool(
        [python, "-c", "import sys; sys.stderr.write('warning: 1 functions have mismatched "
                       "data\\n')"], "a tool that warns"))
    check(said is not None and "mismatched data" in said and "--reuse" in said,
          "a tool that warns and exits with 0 is not passed over: %r" % said)
    check(gate.tool([python, "-c", "import sys; sys.stderr.write('tokens\\n')"],
                    "a tool whose output is on stderr", silent=False).stderr == "tokens\n",
          "a tool whose output is on stderr is read")
    said = refused(lambda: gate.tool([python, "-c", "import sys; sys.exit(3)"], "a tool"))
    check(said is not None and "exit status 3" in said, "a tool that fails: %r" % said)
    said = refused(lambda: gate.tool([os.path.join(SAMPLE, "no-such-tool")], "a tool"))
    check(said is not None and "cannot be run" in said, "a tool that is not there: %r" % said)
    with tempfile.TemporaryDirectory() as directory:
        empty = os.path.join(directory, "empty.profraw")
        open(empty, "w").close()
        said = refused(lambda: gate.merge_profiles(
            {"llvm_profdata": os.path.join(directory, "not-run")}, [empty],
            os.path.join(directory, "merged")))
        check(said is not None and "is empty" in said, "an empty profile: %r" % said)
        said = refused(lambda: gate.merge_profiles(
            {"llvm_profdata": os.path.join(directory, "not-run")},
            [os.path.join(directory, "gone.profraw")], os.path.join(directory, "merged")))
        check(said is not None and "is missing" in said, "a profile that is gone: %r" % said)
        # The profiles of a run are read with the objects of that run only.
        made_up = {"objects": [os.path.join(directory, "library.o")]}
        with open(made_up["objects"][0], "w", encoding="utf-8") as handle:
            handle.write("the object the tests ran with")
        said = refused(lambda: gate.require_objects_of_the_run(made_up, directory))
        check(said is not None and "no record of a whole run" in said,
              "profiles without a record of their objects are not read: %r" % said)
        with open(os.path.join(directory, "objects.json"), "w", encoding="utf-8") as handle:
            json.dump(gate.objects_identity(made_up), handle)
        check(refused(lambda: gate.require_objects_of_the_run(made_up, directory)) is None,
              "the profiles of a run are read with the objects of the run")
        with open(made_up["objects"][0], "w", encoding="utf-8") as handle:
            handle.write("the object of a later build")
        said = refused(lambda: gate.require_objects_of_the_run(made_up, directory))
        check(said is not None and "built again" in said and "--reuse" in said,
              "and not with objects that were built again since: %r" % said)
        for command in ("run", "controls"):
            process = subprocess.run(
                [python, os.path.join(gate.ROOT, "tools", "coverage_gate.py"), command,
                 "--build", directory], capture_output=True, text=True)
            check(process.returncode == 2 and "NOT MEASURED" in process.stderr and
                  "is not a coverage tree" in process.stderr,
                  "`%s` in a directory that is no coverage tree ends with status 2: %d, %r"
                  % (command, process.returncode, process.stderr[-300:]))
    for platform in gate.PLATFORMS:
        check(refused(lambda: gate.require_recorded_platform(platform)) is None,
              "the list is recorded for %s" % platform)
    for platform in ("linux-arm64", "macos-x86_64", "windows-x86_64"):
        said = refused(lambda: gate.require_recorded_platform(platform))
        check(said is not None and platform in said and "--report-only" in said,
              "a platform the list was not recorded for is refused: %r" % said)
    check(gate.platform_of({"system_name": "Linux", "system_processor": "aarch64"}) ==
          "linux-arm64" and
          gate.platform_of({"system_name": "Darwin", "system_processor": "arm64"}) ==
          "macos-arm64" and
          gate.platform_of({"system_name": "Linux", "system_processor": "x86_64"}) ==
          "linux-x86_64", "the platform of a tree")


def main():
    arguments = sys.argv[1:]
    if arguments[:1] == ["--regenerate"] and len(arguments) == 2:
        regenerate(arguments[1])
        return 0
    tree = None
    if arguments[:1] == ["--compile"] and len(arguments) == 2:
        tree = gate.load_tree(arguments[1])
    elif arguments[:1] == ["--tools"] and len(arguments) in (4, 5):
        tree = tools_of(arguments[1:])
    elif arguments:
        print(__doc__)
        return 2
    test_text()
    test_line_counts()
    test_tokens()
    test_function_bodies()
    test_list_checks()
    test_not_a_finding()
    if tree:
        with tempfile.TemporaryDirectory() as directory:
            export, tokens = compile_sample(tree, directory)
            test_tools(tree, directory)
        label = ("%s %s" % (tree["cxx_compiler_id"], tree["cxx_compiler_version"])).strip()
        print("the sample compiled, run and exported, and its tokens printed, by %s" % label)
        test_sample(export, tokens, gate.demangler(tree) or simple_demangle, label)
    else:
        export, tokens = load_committed()
        test_sample(export, tokens, simple_demangle, "the committed output")
    if failures:
        print("%d of %d checks failed" % (failures, checks))
        return 1
    print("%d checks passed" % checks)
    return 0


if __name__ == "__main__":
    sys.exit(main())
