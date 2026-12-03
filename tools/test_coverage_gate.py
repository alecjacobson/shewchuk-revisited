#!/usr/bin/env python3
"""Self-test of tools/coverage_gate.py: what it makes of llvm-cov's output, and
that the comparison with the list fails when it has to.

    tools/test_coverage_gate.py                   # the test coverage.gate_selftest
    tools/test_coverage_gate.py --compile BUILD   # coverage.gate_selftest_compiled
    tools/test_coverage_gate.py --tools CXX LLVM_COV LLVM_PROFDATA [LLVM_CXXFILT]
    tools/test_coverage_gate.py --regenerate BUILD

The subject is a small made-up library, tests/coverage/selftest/src, with one
of everything the gate has a kind of item for: a function that is only
evaluated by the compiler, one that nothing calls, a template of which one
instantiation runs and one does not, two functions of one name, a macro with
a condition, a line that stands twice in a function, a part of a line behind a
return. tests/coverage/selftest/uncovered.json is the list of what its one
test does not execute.

Without an argument the counts are the committed output of `llvm-cov export`
for that library (tests/coverage/selftest/sample.export.json, written by
LLVM 22; the name of the directory is replaced by @ROOT@), so the test needs
no compiler and runs in every build. With --compile the library is compiled,
run and exported with the compiler and the tools of a coverage tree
(-DSHEWCHUK_COVERAGE=ON) and the same checks are made of that output: the
items must be the same whatever version of clang wrote the counts. That is
registered in a coverage tree only. --tools does the same with a compiler and
tools that are named, without a tree: a way to try another version of clang.
--regenerate writes the committed output again.

What is checked:
  * the pieces: the text of a line without its comment, which lines have code,
    the declaration and the name of a function, llvm-cov's rule for the count
    of a line;
  * the items of the sample are exactly those of its list, for either
    platform, and the functions of one name are told apart by their
    declarations;
  * the comparison FAILS as it must: with an entry removed (an item that is
    not on the list), with an entry for a line that is executed, with an entry
    for the first of two equal lines where the second is meant, with an entry
    whose text is not in the source, with an entry that needs a declaration
    and has none, with an entry of another platform;
  * the list's own checks: an entry without a reason or with an unknown
    category, an item named twice, an unknown key; and the check against the
    sources (`verify`), on copies of the sample's list in which a line, a
    condition, a name or a declaration is no longer what the source has;
  * --update: it removes what the measurement does not have and adds what the
    list does not have, without a reason, and the result is then not a valid
    list until the reason is written.

Exit status: 0 every check passed, 1 not, 2 usage.
"""
import copy
import json
import os
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import coverage_gate as gate  # noqa: E402

SAMPLE = os.path.join(gate.ROOT, "tests", "coverage", "selftest")
EXPORT = os.path.join(SAMPLE, "sample.export.json")

failures = 0
checks = 0


def check(condition, what):
    global failures, checks
    checks += 1
    if not condition:
        failures += 1
        print("FAILED: %s" % what)


def tools_of(arguments):
    """The compiler and the tools of --tools, in the form of a coverage tree."""
    version = subprocess.run([arguments[0], "--version"], check=True, capture_output=True,
                             text=True).stdout.split("\n")[0]
    return {"cxx_compiler": arguments[0], "llvm_cov": arguments[1],
            "llvm_profdata": arguments[2],
            "llvm_cxxfilt": arguments[3] if len(arguments) > 3 else "",
            "cxx_compiler_id": version, "cxx_compiler_version": ""}


def compile_sample(tree, directory):
    """The output of `llvm-cov export` for the sample, made with the compiler
    and the tools of a coverage tree."""
    program = os.path.join(directory, "sample")
    profile = os.path.join(directory, "sample.profraw")
    merged = os.path.join(directory, "sample.profdata")
    subprocess.run(
        [tree["cxx_compiler"], "-std=c++20", "-O1", "-fprofile-instr-generate",
         "-fcoverage-mapping", os.path.join(SAMPLE, "src", "sample.cpp"), "-o", program],
        check=True)
    # (Not the profile file of a measurement this test may be part of.)
    environment = dict(os.environ, LLVM_PROFILE_FILE=profile)
    subprocess.run([program], check=True, env=environment)
    subprocess.run([tree["llvm_profdata"], "merge", "-o", merged, profile], check=True)
    output = subprocess.run(
        [tree["llvm_cov"], "export", "-instr-profile=" + merged, program],
        check=True, capture_output=True, text=True).stdout
    return json.loads(output), gate.demangler(tree), tree


def load_export():
    with open(EXPORT, encoding="utf-8") as handle:
        text = handle.read()
    # json.dumps: a Windows path has backslashes, which a JSON string escapes.
    return json.loads(text.replace("\"@ROOT@", json.dumps(SAMPLE)[:-1]))


def regenerate(build):
    with tempfile.TemporaryDirectory() as directory:
        export, _, tree = compile_sample(gate.load_tree(build), directory)
    data = export["data"][0]
    for entry in data["files"]:
        entry["filename"] = entry["filename"].replace(os.path.realpath(SAMPLE), "@ROOT@")
        entry.pop("expansions", None)   # not read, and most of the size
    for function in data["functions"]:
        function["filenames"] = [name.replace(os.path.realpath(SAMPLE), "@ROOT@")
                                 for name in function["filenames"]]
    text = json.dumps(export, indent=1, sort_keys=True)
    if os.path.realpath(gate.ROOT) in text or os.path.expanduser("~") in text:
        raise SystemExit("the output still names a directory of this machine")
    with open(EXPORT, "w", encoding="utf-8") as handle:
        handle.write(text + "\n")
    print("wrote %s (%d bytes; %s %s)" % (os.path.relpath(EXPORT, gate.ROOT), len(text),
                                         tree["cxx_compiler_id"], tree["cxx_compiler_version"]))


def simple_demangle(symbols):
    """The two instantiations of the sample, for a run without llvm-cxxfilt:
    the committed output has the symbols as the compiler wrote them."""
    names = {"_ZN6sample6scaledILi1EEEii": "int sample::scaled<1>(int)",
             "_ZN6sample6scaledILi2EEEii": "int sample::scaled<2>(int)"}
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


def measurement_of(export, demangle):
    return gate.Measurement(export, SAMPLE, demangle)


def test_sample(export, demangle, label):
    measurement = measurement_of(export, demangle)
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
    kinds = sorted(next(k for k in ("not_called", "instantiation", "lines", "branch", "region")
                        if k in item) for item, _ in measured)
    check(kinds == ["branch"] * 6 + ["instantiation"] + ["lines"] * 3 + ["not_called"] * 2 +
          ["region"], "%s: 13 items, of every kind: %r" % (label, kinds))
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
    check(len(instantiations) == 1 and instantiations[0]["executed"] == 1 and
          instantiations[0]["never_executed"] == ["int sample::scaled<2>(int)"],
          "%s: one template, one of its two instantiations runs: %r" % (label, instantiations))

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

    for change in (no_reason, short_reason, no_category, twice, unknown_key, no_items, same_id,
                   platform, top_level, excluded, branch_without_outcome):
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

    for change, count in ((edited_line, 1), (edited_condition, 1), (renamed_function, 1),
                          (edited_declaration, 2), (no_such_macro, 2), (second_of_one, 1),
                          (not_a_source, 1), (compile_time_but_not_constexpr, 1),
                          (compile_time_but_not_a_function, 2)):
        problems = problems_of(change)
        check(len(problems) == count, "the check against the sources sees: %s (%d): %r"
              % (change.__name__, count, problems))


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
    test_list_checks()
    if tree:
        with tempfile.TemporaryDirectory() as directory:
            export, demangle, tree = compile_sample(tree, directory)
        label = ("%s %s" % (tree["cxx_compiler_id"], tree["cxx_compiler_version"])).strip()
        print("the sample compiled, run and exported by %s" % label)
        test_sample(export, demangle or simple_demangle, label)
    else:
        test_sample(load_export(), simple_demangle, "the committed output")
    if failures:
        print("%d of %d checks failed" % (failures, checks))
        return 1
    print("%d checks passed" % checks)
    return 0


if __name__ == "__main__":
    sys.exit(main())
