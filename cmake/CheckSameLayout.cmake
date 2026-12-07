# Two programs have every symbol at the same address, and no source of the
# first includes the generated header with the revision string.
#
#   cmake -DNM=<nm> -DPROGRAM=<program> -DOTHER=<program>
#         -DSOURCE_DIR=<directory of the sources> -DSOURCES=<a.cpp;b.cpp;...>
#         -P CheckSameLayout.cmake
#
# The test bench.revision_moves_nothing (bench/CMakeLists.txt): PROGRAM is the
# benchmark harness and OTHER the same objects linked with a revision string
# of another length (bench/git_revision.cpp is the one translation unit that
# sees the string, and holds it as data of a fixed size). If the string could
# move anything, the two programs would differ in the address of a symbol
# behind it: the harness used to have the string in bench_predicates.cpp,
# where its length decided how long the code of main() was, and every
# function behind it lay 4 bytes further on for the 40 characters of a commit
# than for 8 (docs/benchmarking.md, "The harness's own placement").
#
# The two programs share every object but that one, so a second translation
# unit that saw the string would go unnoticed by the comparison. Hence the
# other half: none of SOURCES but git_revision.cpp, and no header next to
# them, includes bench_git_revision.h.
foreach(variable NM PROGRAM OTHER SOURCE_DIR SOURCES)
  if(NOT DEFINED ${variable})
    message(FATAL_ERROR "CheckSameLayout.cmake: ${variable} is not set")
  endif()
endforeach()

# --- Who sees the string
file(GLOB headers "${SOURCE_DIR}/*.h")
set(seen_by "")
foreach(source IN LISTS SOURCES headers)
  if(NOT IS_ABSOLUTE "${source}")
    set(source "${SOURCE_DIR}/${source}")
  endif()
  get_filename_component(name "${source}" NAME)
  if(name STREQUAL "git_revision.cpp" OR NOT EXISTS "${source}")
    continue()
  endif()
  file(READ "${source}" text)
  if(text MATCHES "#[ \t]*include[ \t]*[\"<]bench_git_revision[.]h[\">]")
    list(APPEND seen_by "${name}")
  endif()
endforeach()
if(seen_by)
  list(JOIN seen_by ", " seen_by)
  message(FATAL_ERROR "FAILED: ${seen_by} includes bench_git_revision.h. The revision string is "
    "for bench/git_revision.cpp alone, which holds it as data of a fixed size: in any other "
    "translation unit its length decides how the compiler builds the string, and code moves.")
endif()

# --- Where the symbols lie
foreach(program PROGRAM OTHER)
  execute_process(COMMAND "${NM}" "${${program}}"
    OUTPUT_VARIABLE symbols_${program} ERROR_VARIABLE error RESULT_VARIABLE status)
  if(NOT status EQUAL 0)
    message(FATAL_ERROR "cannot read the symbols of ${${program}}: ${error}")
  endif()
  string(REGEX REPLACE "\n$" "" symbols_${program} "${symbols_${program}}")
  string(REPLACE ";" "," symbols_${program} "${symbols_${program}}")
  string(REPLACE "\n" ";" symbols_${program} "${symbols_${program}}")
  list(LENGTH symbols_${program} count_${program})
endforeach()
if(count_PROGRAM LESS 100)
  message(FATAL_ERROR "FAILED: nm lists ${count_PROGRAM} symbols of ${PROGRAM}: the comparison "
    "would compare nothing")
endif()
if(NOT symbols_PROGRAM STREQUAL symbols_OTHER)
  set(shown 0)
  set(differences "")
  foreach(line IN LISTS symbols_PROGRAM)
    if(NOT line IN_LIST symbols_OTHER AND shown LESS 5)
      string(APPEND differences "\n  ${line}")
      math(EXPR shown "${shown} + 1")
    endif()
  endforeach()
  message(FATAL_ERROR "FAILED: the harness linked with a revision string of another length has "
    "symbols at other addresses (${count_PROGRAM} and ${count_OTHER} symbols). The first that "
    "the other program does not have where the harness has them:${differences}\n"
    "The revision string moves code or data.")
endif()
message("OK: ${count_PROGRAM} symbols of the harness lie where they lie with a revision string "
  "of another length, and no source of the harness but git_revision.cpp includes the "
  "generated header")
