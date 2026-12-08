# The documents and the release (docs/testing.md, "The documents and the
# release"; CONTRIBUTING.md, "Releasing"). This directory depends on the rest
# of the test suite through shewchuk_add_test(), through whether Python was
# found, and through the two lists of requests for a version that
# ../package/CMakeLists.txt makes of the project's version. Its tests read
# files of the source tree and nothing else: no program of the build, and no
# network.
#
#   release.version   the version is written once, in the project() command
#                     of the top-level CMakeLists.txt, and every place of
#                     README.md, CONTRIBUTING.md and the pages of docs/ that
#                     names it or its tag has it: a tag (v and three
#                     numbers), what stands behind GIT_TAG, the numbers
#                     behind the word "version" and behind the name of the
#                     project, the title of docs/release-notes.md (in the
#                     notes a tag of an older version may stand, directly
#                     behind the word "since"). A
#                     find_package(shewchuk_revisited ...) with a version is
#                     one of the requests that library.package makes of the
#                     installed package, and the table of requests of
#                     docs/building.md has exactly those, each with its
#                     answer; outside that table it is one of those that
#                     the package answers. No CMake file of the project or
#                     of the tests of the package, and no public header,
#                     writes the version as a number. The tool reads the
#                     project() line and makes the requests itself; it is
#                     given what CMake has (PROJECT_VERSION, and the two
#                     lists of ../package/CMakeLists.txt) and requires the
#                     same (tools/check_release.py version)
#   release.notes     docs/release-notes.md is of the tree: its title names
#                     the version; the files, the headers, the tests, the
#                     functions and the macros that it names in code spans
#                     are there, and the functions are all that the public
#                     header declares; what it says was open when the
#                     release was made stands between its marker comments.
#                     Whether that is open on GitHub is asked by hand
#                     (--online), as a step of a release: never here
#                     (tools/check_release.py notes)
#   release.tool      that tool on a made-up tree that is right and on
#                     copies of it with one thing wrong each, and its step
#                     for GitHub on answers of the test's own
#                     (tools/test_check_release.py)
#   docs.links        every link of the Markdown files of the repository to
#                     a file or to a section of the repository leads
#                     somewhere: the file is one that git tracks, the
#                     section is the anchor of a heading as GitHub makes it
#                     (tools/check_links.py). Asks git which files it tracks
#                     (where there is no git it reads the tree)
#   docs.links_tool   that check on made-up trees with one thing wrong each,
#                     and on headings of this repository whose anchors
#                     GitHub made (tools/test_check_links.py). Makes one
#                     small git repository in a temporary directory, where
#                     there is git
if(NOT Python3_FOUND)
  return()
endif()

# One argument for each list: the requests have "<" and spaces in them.
string(REPLACE ";" "|" release_requests_found "${SHEWCHUK_PACKAGE_REQUESTS_FOUND}")
string(REPLACE ";" "|" release_requests_refused "${SHEWCHUK_PACKAGE_REQUESTS_REFUSED}")
if(NOT release_requests_found OR NOT release_requests_refused)
  message(FATAL_ERROR "tests/release: the requests for a version that tests/package makes of "
    "the project's version are not set (SHEWCHUK_PACKAGE_REQUESTS_FOUND, "
    "SHEWCHUK_PACKAGE_REQUESTS_REFUSED): this directory is read behind tests/package")
endif()

shewchuk_add_test(release.version
  "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/check_release.py"
  --root "${PROJECT_SOURCE_DIR}" version
  "--project-version=${PROJECT_VERSION}"
  "--requests-found=${release_requests_found}"
  "--requests-refused=${release_requests_refused}")
shewchuk_add_test(release.notes
  "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/check_release.py"
  --root "${PROJECT_SOURCE_DIR}" notes)
shewchuk_add_test(release.tool
  "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/test_check_release.py")
shewchuk_add_test(docs.links
  "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/check_links.py"
  --root "${PROJECT_SOURCE_DIR}")
shewchuk_add_test(docs.links_tool
  "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/test_check_links.py")
set_tests_properties(release.version release.notes release.tool docs.links docs.links_tool
  PROPERTIES TIMEOUT 120)
