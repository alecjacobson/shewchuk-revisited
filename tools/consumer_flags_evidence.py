#!/usr/bin/env python3
"""Two questions about a change of the project's compile options, asked of
two trees of the project with the compiler at hand (issue #125).

    tools/consumer_flags_evidence.py --base DIR --head DIR --work DIR
                                     [--control DIR]
                                     [--cmake-arg ARG]... [--build-types A,B,...]
                                     [--skip-objects] [--skip-rows] [--markdown FILE]

--base is a tree of the project from before the change (main), --head one
with it. Both are copied, one after the other, to the same directory under
--work and built in the same build directory, so that an object file that
names the place of its source or of its compilation names the same place in
both.

--control is a tree of the project WITHOUT the remedy of issue #125, for the
second question: the tree that the test of the remedy must fail on. It is
the base unless it is given. On the pull request that brought the remedy
the base was such a tree. Since that pull request is merged, every base has
the remedy, and the test passes on it as it passes on the head: a pull
request then names a tree from before the remedy here (the workflow
`Consumer flags` takes the commit in front of the one that brought it), so
that the negative control stays one.

1. THE OBJECTS OF A BUILD THAT HAS NO SUCH FLAG ARE WHAT THEY WERE. For each
   build type (Release, RelWithDebInfo, Debug unless told otherwise) the
   project is configured from each tree with the same arguments, the shipped
   library and its test-only builds are built (shewchuk_predicates,
   shewchuk_predicates_hooked, shewchuk_predicates_expansion_only,
   shewchuk_predicates_portable, and the 1996 file, shewchuk_ref), and every
   object of those targets is compared by its SHA-256. Fails if one differs,
   or if nothing was built. One difference is read further and does not
   fail it: an object in Microsoft's format (COFF) or in ELF that differs
   in its sections of debug information and in no other. clang-cl records
   its command line there, and a change of the project's options is a
   change of the command line; MSVC and clang 21 for Linux record a
   checksum of every source file there, and a change of a comment is a
   change of the file. The sections of code and of data, with their
   relocations, are compared one by one (MSVC's .chks64, which holds a
   checksum of every other section, counts as one of debug information).

2. THE TEST OF THE REMEDY FAILS ON THE TREE WITHOUT IT (the negative control
   of library.consumer_flags, tests/consumer_flags/Check.cmake). The head is
   configured, the command of that test is read from ctest, and it is run
   twice: as it is, which must succeed, and with the tree it consumes
   replaced by the control (--control; the base if none is given), where
   every row of the three kinds of flag and the row of a unity build (the
   rows named "pair-...", "xclang-...", "include-..." and "unity-...") must
   be reported as WRONG. Fails otherwise. (The rows named "group-..." are
   about the remedy itself: a consumer's own group of the project's options
   never made a tree without the remedy drop anything, and that row passes
   there.)

Prints what it found as Markdown (also to --markdown). Exit status 0 if both
hold, 1 if not, 2 if a step could not be run.

Every process it starts is a configuration or a build with four jobs.
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys

TARGETS = ["shewchuk_predicates", "shewchuk_predicates_hooked",
           "shewchuk_predicates_expansion_only", "shewchuk_predicates_portable",
           "shewchuk_ref"]
OBJECT_DIRECTORY = re.compile(r"(shewchuk_predicates[a-z_]*|shewchuk_ref)\.dir")


class StepFailed(Exception):
    pass


def run(command, cwd=None, check=True):
    done = subprocess.run(command, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          text=True, errors="replace")
    if check and done.returncode != 0:
        raise StepFailed("%s\nexit status %d\n%s" % (" ".join(command), done.returncode,
                                                     done.stdout[-4000:]))
    return done


def copy_tree(source, destination):
    """The tree without what is not of it: its repository data and, at its
    top, build directories."""
    if os.path.exists(destination):
        shutil.rmtree(destination)

    def ignore(directory, names):
        if os.path.abspath(directory) != os.path.abspath(source):
            return []
        return [name for name in names
                if name in (".git", ".claude") or name.startswith("build")]

    shutil.copytree(source, destination, symlinks=True, ignore=ignore)


def object_hashes(build):
    """{path below the build directory: SHA-256} of the objects of TARGETS."""
    found = {}
    for directory, _, files in os.walk(build):
        relative = os.path.relpath(directory, build).replace(os.sep, "/")
        if not OBJECT_DIRECTORY.search(relative):
            continue
        for name in files:
            if name.endswith((".o", ".obj")):
                with open(os.path.join(directory, name), "rb") as handle:
                    found[relative + "/" + name] = hashlib.sha256(handle.read()).hexdigest()
    return found


def object_bytes(build):
    """{path below the build directory: the file} of the objects of TARGETS."""
    found = {}
    for path in object_hashes(build):
        with open(os.path.join(build, path), "rb") as handle:
            found[path] = handle.read()
    return found


def coff_sections(data):
    """[(name, SHA-256 of the contents, SHA-256 of the relocations)] of an
    object in Microsoft's format, or None if the file is not one that this
    reads (another format, or the format for more than 65,279 sections)."""
    if len(data) < 20:
        return None
    machine, count, _, symbols, symbol_count, optional, _ = struct.unpack_from("<HHIIIHH", data, 0)
    if machine not in (0x8664, 0x014C, 0xAA64) or count == 0xFFFF:
        return None
    strings = symbols + 18 * symbol_count
    sections = []
    for index in range(count):
        header = 20 + optional + 40 * index
        if header + 40 > len(data):
            return None
        (name, _, _, size, pointer, relocations, _, relocation_count, _, _) = struct.unpack_from(
            "<8sIIIIIIHHI", data, header)
        name = name.rstrip(b"\0").decode("latin-1")
        if name.startswith("/") and name[1:].isdigit():
            start = strings + int(name[1:])
            name = data[start:data.index(b"\0", start)].decode("latin-1")
        contents = data[pointer:pointer + size] if pointer else b""
        relocated = data[relocations:relocations + 10 * relocation_count] if relocations else b""
        sections.append((name, hashlib.sha256(contents).hexdigest(),
                         hashlib.sha256(relocated).hexdigest()))
    return sections


def elf_sections(data):
    """[(name, SHA-256 of the contents, "")] of an ELF object, or None if the
    file is not one. The relocations of a section are a section of their
    own there (.rela.text), and are compared as one."""
    if len(data) < 52 or data[:4] != b"\x7fELF" or data[4] not in (1, 2) or data[5] not in (1, 2):
        return None
    order = "<" if data[5] == 1 else ">"
    if data[4] == 2:
        offset, = struct.unpack_from(order + "Q", data, 40)
        entry_size, count, names_index = struct.unpack_from(order + "HHH", data, 58)
    else:
        offset, = struct.unpack_from(order + "I", data, 32)
        entry_size, count, names_index = struct.unpack_from(order + "HHH", data, 46)
    if offset == 0 or count == 0 or offset + entry_size * count > len(data):
        return None

    def header(index):
        at = offset + entry_size * index
        if data[4] == 2:
            name, kind, _, _, start, size = struct.unpack_from(order + "IIQQQQ", data, at)
        else:
            name, kind, _, _, start, size = struct.unpack_from(order + "IIIIII", data, at)
        return name, kind, start, size

    _, _, names_start, names_size = header(names_index)
    names = data[names_start:names_start + names_size]
    sections = []
    for index in range(count):
        name, kind, start, size = header(index)
        text = names[name:names.index(b"\0", name)].decode("latin-1")
        contents = b"" if kind == 8 else data[start:start + size]   # 8: no bits in the file
        sections.append((text, hashlib.sha256(contents).hexdigest(), ""))
    return sections


# Sections that hold debug information, or (MSVC's .chks64) a checksum of
# every other section of the object.
DEBUG_SECTION = re.compile(r"^[.](debug|rela?[.]debug|chks64$)")


def sections_that_differ(base, head):
    """The names of the sections in which two objects differ, or None if
    they cannot be compared section by section (another format than COFF
    and ELF, or not the same sections in the same order)."""
    one, other = coff_sections(base), coff_sections(head)
    if one is None or other is None:
        one, other = elf_sections(base), elf_sections(head)
    if one is None or other is None or len(one) != len(other):
        return None
    differing = []
    for (name, contents, relocated), (other_name, other_contents, other_relocated) in zip(
            one, other):
        if name != other_name:
            return None
        if (contents, relocated) != (other_contents, other_relocated):
            differing.append(name)
    return differing


def only_debug_sections_differ(base, head):
    """Whether two objects have the same sections in the same order and
    differ in none but those of debug information."""
    differing = sections_that_differ(base, head)
    return differing is not None and all(DEBUG_SECTION.match(name) for name in differing)


def library_command(build):
    """The command line of src/predicates.cpp in the shipped library, where
    the generator writes one."""
    path = os.path.join(build, "compile_commands.json")
    if not os.path.exists(path):
        return None
    with open(path, encoding="utf-8") as handle:
        for entry in json.load(handle):
            command = entry.get("command", "")
            if "shewchuk_predicates.dir" in command and entry["file"].endswith("predicates.cpp"):
                return command
    return None


def configure(tree, build, build_type, cmake_args):
    if os.path.exists(build):
        shutil.rmtree(build)
    run(["cmake", "-S", tree, "-B", build, "-DCMAKE_BUILD_TYPE=" + build_type,
         "-DSHEWCHUK_BUILD_BENCH=OFF", "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON"] + cmake_args)


def compare_objects(args, lines):
    tree = os.path.join(args.work, "tree")
    build = os.path.join(args.work, "build")
    same = True
    lines.append("| build type | objects | every one byte for byte the base's |")
    lines.append("|---|--:|---|")
    commands = []
    for build_type in args.build_types.split(","):
        hashes = {}
        contents = {}
        for name, source in (("base", args.base), ("head", args.head)):
            copy_tree(source, tree)
            configure(tree, build, build_type, args.cmake_arg)
            run(["cmake", "--build", build, "--config", build_type, "-j", "4",
                 "--target"] + TARGETS)
            hashes[name] = object_hashes(build)
            contents[name] = object_bytes(build)
            command = library_command(build)
            if command:
                commands.append("%s, %s: `%s`" % (build_type, name,
                                                  command.replace(args.work, "WORK")))
        differing = sorted(path for path in set(hashes["base"]) | set(hashes["head"])
                           if hashes["base"].get(path) != hashes["head"].get(path))
        debug_only = [path for path in differing
                      if path in contents["base"] and path in contents["head"]
                      and only_debug_sections_differ(contents["base"][path],
                                                     contents["head"][path])]
        verdict = "yes"
        if not hashes["head"]:
            verdict = "**NOTHING WAS BUILT**"
            same = False
        elif differing and len(debug_only) == len(differing):
            names = sorted({name for path in differing for name in sections_that_differ(
                contents["base"][path], contents["head"][path])})
            verdict = ("no: %d of them differ, in their sections of debug information (%s), "
                       "which record the command line or a checksum of each source file, and "
                       "in no other: the sections of code and of data and their relocations "
                       "are the same" % (len(differing), ", ".join("`%s`" % name
                                                                   for name in names)))
        elif differing:
            verdict = "**NO**: " + ", ".join("`%s`" % path for path in differing)
            same = False
        lines.append("| %s | %d | %s |" % (build_type, len(hashes["head"]), verdict))
        for path in sorted(hashes["head"]):
            print("%s  %s  %s" % (build_type, hashes["head"][path][:16], path))
    lines.append("")
    lines.append("The command line of `src/predicates.cpp` in the shipped library:")
    lines.append("")
    lines.extend("- " + command for command in commands)
    lines.append("")
    return same


def test_command(build):
    listed = run(["ctest", "--test-dir", build, "-C", "Release", "--show-only=json-v1",
                  "-R", "^library[.]consumer_flags$"]).stdout
    tests = json.loads(listed)["tests"]
    if len(tests) != 1:
        raise StepFailed("ctest lists %d tests named library.consumer_flags" % len(tests))
    return tests[0]["command"]


def run_rows(args, lines):
    tree = os.path.join(args.work, "tree")
    build = os.path.join(args.work, "build")
    copy_tree(args.head, tree)
    configure(tree, build, "Release", args.cmake_arg)
    command = test_command(build)
    base = os.path.join(args.work, "base-tree")
    copy_tree(args.control or args.base, base)
    control_name = ("a tree without the remedy (the negative control)" if args.control
                    else "base (the negative control)")
    holds = True
    lines.append("| the tree whose library the consumer projects take | exit status | rows of "
                 "the three kinds of flag and of a unity build | of them as they must be | of "
                 "them WRONG | other rows as they must be | refused at configure time |")
    lines.append("|---|--:|--:|--:|--:|--:|--:|")
    for name, root in (("head", None), (control_name, base)):
        this = list(command)
        if root:
            this = ["-DROOT=" + root if argument.startswith("-DROOT=") else argument
                    for argument in this]
        done = run(this, check=False)
        text = done.stdout
        print(text)
        wrong = set(re.findall(r"^-- ([^:\n]+): WRONG: ", text, re.M))
        right = (set(re.findall(
            r"^-- ([^:\n]+):   ok: every object of the library is the one without the flag",
            text, re.M)) | set(re.findall(
                r"^-- ([^:\n]+): ok: refused when the library is built", text, re.M))) - wrong
        refused = len(re.findall(r"ok: refused at configure time", text))
        of_a_kind = {row for row in wrong | right
                     if row.startswith(("pair-", "xclang-", "include-", "unity-"))}
        lines.append("| %s | %d | %d | %d | %d | %d | %d |" % (
            name, done.returncode, len(of_a_kind), len(of_a_kind & right),
            len(of_a_kind & wrong), len(right - of_a_kind), refused))
        if root is None:
            rows_of_the_head = of_a_kind
            if done.returncode != 0 or wrong or not of_a_kind:
                holds = False
        else:
            if done.returncode == 0 or of_a_kind != rows_of_the_head or of_a_kind & right:
                holds = False
            lines.append("")
            lines.append("What the test says of %s:" % ("that tree" if args.control
                                                         else "the base"))
            lines.append("")
            lines.append("```")
            lines.extend(line.replace(args.work, "WORK") for line in text.splitlines()
                         if re.match(r"-- [^ ]+:   WRONG|-- [^ ]+: WRONG|-- \d+ rows", line))
            lines.append("```")
    lines.append("")
    return holds


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--base", required=True)
    parser.add_argument("--head", required=True)
    parser.add_argument("--work", required=True)
    parser.add_argument("--control")
    parser.add_argument("--cmake-arg", action="append", default=[])
    parser.add_argument("--build-types", default="Release,RelWithDebInfo,Debug")
    parser.add_argument("--skip-objects", action="store_true")
    parser.add_argument("--skip-rows", action="store_true")
    parser.add_argument("--markdown")
    args = parser.parse_args()
    args.base, args.head, args.work = (os.path.abspath(path)
                                       for path in (args.base, args.head, args.work))
    if args.control:
        args.control = os.path.abspath(args.control)
    os.makedirs(args.work, exist_ok=True)
    lines = []
    holds = True
    try:
        if not args.skip_objects:
            lines.append("**The objects of a build without such a flag** (the shipped library, "
                         "its test-only builds and the 1996 file), base against head:")
            lines.append("")
            holds = compare_objects(args, lines) and holds
        if not args.skip_rows:
            lines.append("**`library.consumer_flags`**, on the head and on %s:" % (
                "a tree without the remedy" if args.control else "the base"))
            lines.append("")
            holds = run_rows(args, lines) and holds
    except StepFailed as failure:
        print("\n".join(lines))
        print("A STEP FAILED:\n%s" % failure)
        return 2
    lines.append("Both hold." if holds else "**NOT AS IT MUST BE.**")
    text = "\n".join(lines) + "\n"
    print(text)
    if args.markdown:
        with open(args.markdown, "w", encoding="utf-8") as handle:
            handle.write(text)
    return 0 if holds else 1


if __name__ == "__main__":
    sys.exit(main())
