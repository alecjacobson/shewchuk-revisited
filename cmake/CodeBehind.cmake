# Links objects of the benchmark harness into one relocatable object whose
# code lies behind all other code of a program (bench/CMakeLists.txt, "The
# code that lies behind all other code"). For the linker of macOS.
#
#   cmake -DNM=<nm> -DLD=<ld> "-DOBJECTS=<a.o>|<b.o>" -DOUTPUT=<out.o>
#         -DSECTION=<name> -P CodeBehind.cmake
#
# Two things are done to the objects:
#
#   1. The section of their code gets another name: __TEXT,<name> in the
#      place of __TEXT,__text and of __TEXT,__textcoal_nt (where GCC puts
#      the functions of templates and other functions that several objects
#      may define). A program is laid out section by section, __text first,
#      so this code follows all other code wherever the object stands on the
#      link line, and its size moves nothing. (<name> is a section of the
#      program's own, or one that the program has anyway: a section more
#      makes the header of the program longer, and the code behind the
#      header can move for that.)
#   2. Only the functions and variables that the objects define for others
#      stay visible: every definition that another object may have as well (a
#      function of a template of the standard library, an inline function of
#      a header) becomes a local one. Otherwise the linker, which keeps one
#      definition of such a function, could keep this one, which lies behind
#      all other code, and drop the one of an object in front, and what lay
#      behind that function would move up by its length. (Seen with GCC 16:
#      the library moved by 128 bytes, the length of a destructor of
#      std::vector that tests/generators.cpp defines too.)
#
# It fails with a message if the objects define nothing for others, which is
# what a list of symbols in another format than `nm -m` of macOS would look
# like.
foreach(variable NM LD OBJECTS OUTPUT SECTION)
  if(NOT DEFINED ${variable} OR "${${variable}}" STREQUAL "")
    message(FATAL_ERROR "CodeBehind.cmake: -D${variable}=... is missing")
  endif()
endforeach()
string(REPLACE "|" ";" objects "${OBJECTS}")

# What the objects define for others: external and not weak. `nm -m` prints
#   <address> (<segment>,<section>) [weak] external <name>
# for a definition, and "(undefined) external <name>" for a reference.
set(exported "")
foreach(object ${objects})
  execute_process(COMMAND "${NM}" -m "${object}" OUTPUT_VARIABLE symbols RESULT_VARIABLE status
    ERROR_VARIABLE errors)
  if(NOT status EQUAL 0)
    message(FATAL_ERROR "CodeBehind.cmake: ${NM} -m ${object} failed: ${errors}")
  endif()
  string(REGEX MATCHALL "[0-9a-fA-F]+ \\(__[A-Za-z_]+,[A-Za-z_]+\\) external [^\n]+" lines
    "${symbols}")
  foreach(line ${lines})
    string(REGEX REPLACE "^.* external " "" name "${line}")
    list(APPEND exported "${name}")
  endforeach()
endforeach()
if(NOT exported)
  message(FATAL_ERROR "CodeBehind.cmake: found no definition for other objects in ${objects} "
    "(is ${NM} the nm of macOS, whose -m this script reads?)")
endif()
list(REMOVE_DUPLICATES exported)
string(REPLACE ";" "\n" exported_text "${exported}")
file(WRITE "${OUTPUT}.exported" "${exported_text}\n")

execute_process(COMMAND "${LD}" -r
    -rename_section __TEXT __text __TEXT "${SECTION}"
    -rename_section __TEXT __textcoal_nt __TEXT "${SECTION}"
    -exported_symbols_list "${OUTPUT}.exported"
    ${objects} -o "${OUTPUT}"
  RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE errors)
if(NOT status EQUAL 0)
  message(FATAL_ERROR "CodeBehind.cmake: ${LD} -r failed: ${output}${errors}")
endif()
