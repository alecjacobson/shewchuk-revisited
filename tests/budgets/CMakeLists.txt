# Budgets for what the shipped library costs besides time: the size of its
# code, the stack frames of its functions, what its header puts into a
# translation unit, the symbols it exports. tools/budgets.py measures them and
# compares them with tools/budgets.json; docs/budgets.md is the report.
#
#   library.budgets           the gate. The numbers are compared only in a
#                             Release build without sanitizers that is not a
#                             coverage tree; any other build prints its
#                             numbers and reports itself as skipped. A Release
#                             build whose configuration has no entry in the
#                             file is skipped too, and fails if the
#                             environment variable SHEWCHUK_BUDGETS_REQUIRED
#                             is set, as it is in the CI workflow. The header
#                             is compared in every build, and the exported
#                             functions in every build without sanitizers.
#   negative_control.budgets  the same measurement on a library in miniature
#                             (control.cpp) whose frames, calls and symbols
#                             are known by construction: it must find the
#                             planted frame, the chain below the entry, the
#                             locals that a function keeps in the red zone
#                             where the ABI has one, the calls through a
#                             pointer, the call out of the library, the
#                             address taken and the recursion, and the gate
#                             must fail on budgets that are too small, too
#                             large, or for other symbols, and on a frame
#                             that grows where no chain passes.
#   budgets.report            docs/budgets.md and the block of docs/building.md
#                             are what `tools/budgets.py report` makes of
#                             tools/budgets.json and bench/results, and the
#                             file is one that `record` can have written.
#   budgets.tool              tools/test_budgets.py: the readers and the rules
#                             of the gate on made-up input.
#
# The frames come from the compiler: the sources of the library are compiled
# twice more with the flags of the target shewchuk_predicates, copied from
# it, once with the option that makes the compiler write the frame of every
# function (clang: -fstack-usage; GCC: -fcallgraph-info=su as well, which
# names the functions by their symbols) and once to assembly, from which the
# tool reads who calls whom. The gate requires the objects of the first
# compilation to be the members of the shipped archive byte for byte. MSVC
# has no such option; there the tool reads the unwind information and the
# relocations of the shipped objects. In a sanitizer build, with clang-cl,
# with a compiler that lacks the options and for an architecture whose
# assembly the tool does not read (it reads that of x86 and of arm64: not of
# 32-bit Arm, not of s390x) there is no second compilation and the frames are
# not measured; the sizes of the code and the symbols are. For WebAssembly
# nothing is measured (the tool reads ELF, Mach-O and COFF objects): the gate
# and its control are registered and report themselves as skipped.
#
# In a coverage tree (SHEWCHUK_COVERAGE, ../coverage/CMakeLists.txt) the two
# objects of the library carry the counters of clang's source-based coverage:
# their code and their frames are not those of the library that ships. There
# the library is not compiled a second time, the manifest says what the tree
# is, and the gate compares no number, as in a sanitizer build. The control
# is not instrumented and is measured as in any other build. The manifest is
# written when the tree is configured and the archive when it is built, so
# the gate holds the one against the other: it fails if the manifest says
# coverage tree and an object of the archive has code without counters (a
# tree configured with the option and not built since), or if the manifest
# of such a tree names a second compilation of the library.
#
# This directory depends on the rest of the test suite only through
# shewchuk_add_test().
find_package(Python3 COMPONENTS Interpreter)
if(NOT Python3_FOUND)
  message(STATUS "Python 3 not found: the budget tests are not registered")
  return()
endif()

# The control. The flags of the library, so that what a compiler does to the
# library's frames it does to these.
add_library(shewchuk_budget_control STATIC control.cpp)
target_compile_features(shewchuk_budget_control PRIVATE cxx_std_20)
target_link_libraries(shewchuk_budget_control PRIVATE shewchuk_strict_fp shewchuk_sanitize)

# Is the target one whose assembly tools/budgets.py reads? Asked of the
# compiler with the build's flags: what CMake calls the processor is the
# host's in a build that names its target by a flag (-m32), and whatever the
# toolchain file says in a cross build.
include(CheckCXXSourceCompiles)
check_cxx_source_compiles("
#if defined(__x86_64__) || defined(__i386__) || defined(__aarch64__)
#elif defined(_M_X64) || defined(_M_IX86) || defined(_M_ARM64)
#else
#error neither x86 nor arm64
#endif
int main() { return 0; }
" SHEWCHUK_BUDGET_TOOL_READS_THE_ASSEMBLY)

set(budget_frames_unavailable "")
if(SHEWCHUK_FP_COMPILER_KIND STREQUAL "msvc")
  # No second compilation: the tool reads the shipped objects.
elseif(NOT SHEWCHUK_FP_COMPILER_KIND STREQUAL "gnu")
  set(budget_frames_unavailable
    "no way to read frames is implemented for this compiler (${CMAKE_CXX_COMPILER_ID})")
elseif(SHEWCHUK_SANITIZE)
  set(budget_frames_unavailable "a sanitizer build is not measured")
elseif(NOT SHEWCHUK_BUDGET_TOOL_READS_THE_ASSEMBLY)
  set(budget_frames_unavailable
    "the tool reads the assembly of x86 and of arm64 only, and this build is for another architecture (${CMAKE_SYSTEM_PROCESSOR})")
else()
  include(CheckCXXCompilerFlag)
  check_cxx_compiler_flag(-fstack-usage SHEWCHUK_HAVE_STACK_USAGE)
  if(NOT SHEWCHUK_HAVE_STACK_USAGE)
    set(budget_frames_unavailable "the compiler does not accept -fstack-usage")
  elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    check_cxx_compiler_flag(-fcallgraph-info=su SHEWCHUK_HAVE_CALLGRAPH_INFO)
    if(NOT SHEWCHUK_HAVE_CALLGRAPH_INFO)
      set(budget_frames_unavailable
        "this GCC does not accept -fcallgraph-info=su (GCC 10), and its -fstack-usage alone names functions as they are declared, not by their symbols")
    endif()
  endif()
endif()

# shewchuk_budget_twins(<library>): the sources of <library> compiled twice
# more, with every property of <library> that reaches its compile command.
function(shewchuk_budget_twins library)
  get_target_property(sources ${library} SOURCES)
  get_target_property(source_dir ${library} SOURCE_DIR)
  set(absolute_sources "")
  foreach(source IN LISTS sources)
    get_filename_component(source "${source}" ABSOLUTE BASE_DIR "${source_dir}")
    list(APPEND absolute_sources "${source}")
  endforeach()
  foreach(kind stack_usage assembly)
    set(twin ${library}_budget_${kind})
    add_library(${twin} OBJECT ${absolute_sources})
    foreach(property COMPILE_OPTIONS COMPILE_DEFINITIONS COMPILE_FLAGS COMPILE_FEATURES
        INCLUDE_DIRECTORIES LINK_LIBRARIES CXX_STANDARD CXX_STANDARD_REQUIRED CXX_EXTENSIONS
        POSITION_INDEPENDENT_CODE INTERPROCEDURAL_OPTIMIZATION CXX_VISIBILITY_PRESET
        VISIBILITY_INLINES_HIDDEN OSX_ARCHITECTURES)
      get_target_property(value ${library} ${property})
      if(NOT value STREQUAL "value-NOTFOUND")
        set_property(TARGET ${twin} PROPERTY ${property} "${value}")
      endif()
    endforeach()
  endforeach()
  target_compile_options(${library}_budget_stack_usage PRIVATE -fstack-usage)
  if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(${library}_budget_stack_usage PRIVATE -fcallgraph-info=su)
  endif()
  # The compiler stops behind the assembly, which it writes where CMake
  # expects the object. (clang's driver then warns that the -c of CMake's
  # command is unused.)
  target_compile_options(${library}_budget_assembly PRIVATE -S)
  if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(${library}_budget_assembly PRIVATE -Wno-unused-command-line-argument)
  endif()
endfunction()

# A coverage tree. The option is declared in ../coverage/CMakeLists.txt, which
# is read after this file and adds the coverage flags to shewchuk_predicates
# there: a twin made here would copy the target's options without them, and
# its frames would be those of other code than the tree's library. (Given on
# the command line, or set in an earlier run, the option is in the cache by
# the time this file is read.)
set(budget_coverage_tree "")
if(SHEWCHUK_COVERAGE)
  set(budget_coverage_tree "ON")
endif()

set(budget_twin_lines "")
if(SHEWCHUK_FP_COMPILER_KIND STREQUAL "gnu" AND NOT budget_frames_unavailable)
  if(NOT budget_coverage_tree)
    shewchuk_budget_twins(shewchuk_predicates)
    list(APPEND budget_twin_lines
      "stack_usage=$<TARGET_OBJECTS:shewchuk_predicates_budget_stack_usage>"
      "assembly=$<TARGET_OBJECTS:shewchuk_predicates_budget_assembly>")
  endif()
  shewchuk_budget_twins(shewchuk_budget_control)
  list(APPEND budget_twin_lines
    "control_stack_usage=$<TARGET_OBJECTS:shewchuk_budget_control_budget_stack_usage>"
    "control_assembly=$<TARGET_OBJECTS:shewchuk_budget_control_budget_assembly>")
endif()

# What the tool needs to know about this build: one name=value per line, a
# file per configuration.
set(budget_manifest "${CMAKE_CURRENT_BINARY_DIR}/manifest-$<CONFIG>.txt")
string(JOIN "\n" budget_manifest_text
  "config=$<CONFIG>"
  "system=${CMAKE_SYSTEM_NAME}"
  "kind=${SHEWCHUK_FP_COMPILER_KIND}"
  "sanitize=${SHEWCHUK_SANITIZE}"
  "coverage=${budget_coverage_tree}"
  "cxx=${CMAKE_CXX_COMPILER}"
  "cxx_id=${CMAKE_CXX_COMPILER_ID}"
  "cxx_version=${CMAKE_CXX_COMPILER_VERSION}"
  "cxx_flags=${CMAKE_CXX_FLAGS}"
  "cxx_flags_release=${CMAKE_CXX_FLAGS_RELEASE}"
  "cxx_flags_relwithdebinfo=${CMAKE_CXX_FLAGS_RELWITHDEBINFO}"
  "cxx_flags_minsizerel=${CMAKE_CXX_FLAGS_MINSIZEREL}"
  "cxx_flags_debug=${CMAKE_CXX_FLAGS_DEBUG}"
  "cxx_standard_flag=${CMAKE_CXX20_STANDARD_COMPILE_OPTION}"
  "cc=${CMAKE_C_COMPILER}"
  "c_flags=${CMAKE_C_FLAGS}"
  "include=${PROJECT_SOURCE_DIR}/include"
  "work=${CMAKE_CURRENT_BINARY_DIR}"
  "library=$<TARGET_FILE:shewchuk_predicates>"
  "control_library=$<TARGET_FILE:shewchuk_budget_control>"
  "frames_unavailable=${budget_frames_unavailable}"
  ${budget_twin_lines})
file(GENERATE OUTPUT "${budget_manifest}" CONTENT "${budget_manifest_text}\n")

if(CMAKE_SYSTEM_NAME MATCHES "^(Emscripten|WASI)$")
  # WebAssembly objects: the tool does not read them, so it has no size, no
  # symbol and no frame to compare. (The header is the one that every other
  # leg compares.)
  foreach(name library.budgets negative_control.budgets)
    add_test(NAME ${name} COMMAND "${CMAKE_COMMAND}" -E echo
      "SKIPPED: tools/budgets.py reads ELF, Mach-O and COFF objects, and the objects of this build are WebAssembly modules: nothing is measured")
    set_tests_properties(${name} PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED:")
  endforeach()
else()
  shewchuk_add_test(library.budgets
    "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/budgets.py" check
    --manifest "${budget_manifest}")
  shewchuk_add_test(negative_control.budgets
    "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/test_budgets.py"
    --control "${budget_manifest}")
endif()
shewchuk_add_test(budgets.report
  "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/budgets.py" report --check)
shewchuk_add_test(budgets.tool
  "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/test_budgets.py")
