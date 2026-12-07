# What a compiler does with a floating-point option that stands BEHIND the
# project's own options (cmake/StrictFloatingPoint.cmake), before anything is
# built: whether it accepts the option, which predefined macros change, and
# whether src/predicates.cpp then stops at one of its guards. Used by the
# scan of tests/build_flags (opt-in, -DSHEWCHUK_FLAG_SCAN=ON), which then
# builds the library with each option and runs it.
#
# The functions take the compiler, its kind (gnu or msvc, as
# cmake/StrictFloatingPoint.cmake names them) and the options in front (the
# build's flags followed by the project's options) as a list.

# shewchuk_fp_option_rows(<out> <kind> <compiler id>): the options that are
# looked at, one list entry per row. The fast-math family and its relatives:
# every option that tells the compiler what it may assume about
# floating-point values or about the environment, or that selects a
# floating-point model.
#
# An entry "pragma:<text>" is the same request in the other spelling a build
# has for it: the line "#pragma <text>" in front of the source, in a file
# that the command line includes before it (-include; /FI with MSVC), as a
# forced include or a file earlier in a unity build does. The pragmas are a
# compiler's own, so the list of them depends on the compiler id (GNU, one
# of the clangs, MSVC); another compiler would ignore them with a warning.
# The scan builds the source without the line that includes
# src/pragma_state.h, which puts such state back or refuses it (issue 125):
# these rows say what the pragma does to a source that has no such line.
function(shewchuk_fp_option_rows out kind compiler_id)
  if(kind STREQUAL "gnu")
    set(rows
      "-ffinite-math-only"
      "-fno-honor-nans"
      "-fno-honor-infinities"
      "-fno-honor-nans -fno-honor-infinities"
      "-fno-signed-zeros"
      "-fno-trapping-math"
      "-fassociative-math"
      "-fassociative-math -fno-signed-zeros -fno-trapping-math"
      "-freciprocal-math"
      "-funsafe-math-optimizations"
      "-fapprox-func"
      "-fno-math-errno"
      "-fmath-errno"
      "-frounding-math"
      "-fcx-limited-range"
      "-ffp-contract=on"
      "-ffp-contract=fast"
      "-ffp-model=precise"
      "-ffp-model=strict"
      "-ffp-model=fast"
      "-ffp-model=aggressive"
      "-ffp-exception-behavior=ignore"
      "-ffp-exception-behavior=maytrap"
      "-ffp-exception-behavior=strict"
      "-fexcess-precision=fast"
      "-ffloat-store"
      "-fsignaling-nans"
      "-fdenormal-fp-math=preserve-sign"
      "-fdenormal-fp-math=positive-zero"
      "-Ofast"
      "-ffast-math"
      # -ffast-math with a part of it taken back: no longer __FAST_MATH__, and
      # reassociation is still on.
      "-ffast-math -fno-finite-math-only"
      # clang's own option for reassociation, which its driver's
      # -fassociative-math passes on only together with two others.
      "-Xclang -mreassociate"
      # Contraction asked of clang's compiler proper, in each of its modes.
      # The driver puts such an option behind every option that it makes of
      # its own, wherever it stands on the command line, so the project's
      # two driver options do not take it back. The project's own
      # -Xclang -ffp-contract=off does, where it stands behind the option
      # (a consumer's flags are in front of the project's: issue 125,
      # tests/consumer_flags); in these rows it stands in front of it.
      "-Xclang -ffp-contract=fast"
      "-Xclang -ffp-contract=on"
      "-Xclang -ffp-contract=fast-honor-pragmas")
    if(compiler_id STREQUAL "GNU")
      list(APPEND rows
        "pragma:GCC optimize(\"fp-contract=fast\")"
        "pragma:GCC optimize(\"fp-contract=on\")"
        "pragma:GCC optimize(\"no-signed-zeros\")"
        "pragma:GCC optimize(\"finite-math-only\")"
        "pragma:GCC optimize(\"associative-math\", \"no-signed-zeros\", \"no-trapping-math\")"
        "pragma:GCC optimize(\"unsafe-math-optimizations\")"
        "pragma:GCC optimize(\"fast-math\")"
        "pragma:GCC optimize(\"Ofast\")")
    else()
      list(APPEND rows
        "pragma:clang fp contract(fast)"
        "pragma:STDC FP_CONTRACT ON"
        "pragma:clang fp contract(on)"
        "pragma:float_control(precise, on)"
        # Every function of such a region gets the attribute optnone, and
        # in a function with it clang's front end contracts within an
        # expression, whatever the options say.
        "pragma:clang optimize off"
        "pragma:clang fp reassociate(on)"
        "pragma:float_control(precise, off)"
        # A rounding direction for the rest of the file. Clang says that it
        # does not support the pragma, and rounds what it computes itself
        # (the constants of the source) in that direction. Not FE_UPWARD:
        # the source without src/pragma_state.h does not compile under it
        # (a static_assert of src/constants.h), and the scan could not be
        # built.
        "pragma:STDC FENV_ROUND FE_DOWNWARD"
        "pragma:STDC FENV_ROUND FE_TOWARDZERO"
        # Stricter exception semantics, which the project leaves.
        "pragma:STDC FENV_ACCESS ON"
        "pragma:clang fp exceptions(strict)")
    endif()
  elseif(kind STREQUAL "msvc")
    set(rows
      "/fp:except"
      "/fp:except-"
      "/fp:strict"
      "/fp:precise"
      "/fp:fast"
      "/fp:contract"
      "pragma:fp_contract(on)"
      "pragma:float_control(precise, off)"
      "pragma:optimize(\"\", off)"
      "pragma:fenv_access(on)"
      "pragma:float_control(except, on)")
  else()
    set(rows "")
  endif()
  set(${out} "${rows}" PARENT_SCOPE)
endfunction()

# The options that make the compiler read a source without generating code,
# and those that make it print its predefined macros.
function(shewchuk_fp_compiler_modes syntax_out macros_out include_out kind)
  if(kind STREQUAL "msvc")
    set(${syntax_out} /nologo /std:c++20 /Zs PARENT_SCOPE)
    set(${macros_out} /nologo /std:c++20 /EP PARENT_SCOPE)
    set(${include_out} "/I" PARENT_SCOPE)
  else()
    # -Wno-error, behind every other option: a warning that the build's flags
    # turn into an error must not stop the compiler in front of the guard.
    set(${syntax_out} -std=c++20 -fsyntax-only -Wno-error PARENT_SCOPE)
    set(${macros_out} -std=c++20 -dM -E -Wno-error PARENT_SCOPE)
    set(${include_out} "-I" PARENT_SCOPE)
  endif()
endfunction()

# shewchuk_fp_predefined_macros(<out> <cxx> <kind> <empty source> <options>...)
# The predefined macros as a sorted list of "NAME VALUE" (GCC and clang: all
# of them; MSVC: the five that name its floating-point model), or the one
# entry "NOT-ACCEPTED <first line of the compiler's message>" if the compiler
# does not take the options.
function(shewchuk_fp_predefined_macros out cxx kind empty)
  shewchuk_fp_compiler_modes(syntax_only print_macros include_flag "${kind}")
  set(source "${empty}")
  if(kind STREQUAL "msvc")
    # MSVC does not list its macros. The ones that say which floating-point
    # model is selected are asked by name: a line of the probe comes back as
    # "NAME" VALUE, or as "NAME" NAME where the macro is not defined.
    set(source "${empty}.macros.cpp")
    set(probe "")
    foreach(name _M_FP_PRECISE _M_FP_STRICT _M_FP_FAST _M_FP_EXCEPT _M_FP_CONTRACT)
      string(APPEND probe "\"${name}\" ${name}\n")
    endforeach()
    file(WRITE "${source}" "${probe}")
  endif()
  execute_process(COMMAND "${cxx}" ${ARGN} ${print_macros} "${source}"
    OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE result)
  if(NOT result EQUAL 0)
    string(REGEX REPLACE "[\r\n].*$" "" first_line "${errors}${output}")
    string(REGEX REPLACE "[;\t]" " " first_line "${first_line}")
    set(${out} "NOT-ACCEPTED ${first_line}" PARENT_SCOPE)
    return()
  endif()
  # A list of lines: no character that CMake reads as part of a list.
  string(REGEX REPLACE "[][;\t]" " " output "${output}")
  string(REGEX REPLACE "\r?\n" ";" lines "${output}")
  set(macros "")
  set(asked 0)
  foreach(line IN LISTS lines)
    if(line MATCHES "^#define +([^ ]+) ?(.*)$")
      # Always "NAME VALUE" with one space, also for a macro without a value.
      list(APPEND macros "${CMAKE_MATCH_1} ${CMAKE_MATCH_2}")
    elseif(line MATCHES "^\"([A-Za-z0-9_]+)\" +(.*)$")
      math(EXPR asked "${asked} + 1")
      set(asked_name "${CMAKE_MATCH_1}")
      string(STRIP "${CMAKE_MATCH_2}" asked_value)
      if(NOT asked_name STREQUAL asked_value)
        list(APPEND macros "${asked_name} ${asked_value}")
      endif()
    endif()
  endforeach()
  if(kind STREQUAL "msvc" AND asked EQUAL 5)
    # Asked and answered: none of the five defined is an answer too.
    list(APPEND macros "(asked) _M_FP_PRECISE _M_FP_STRICT _M_FP_FAST _M_FP_EXCEPT _M_FP_CONTRACT")
  endif()
  if(NOT macros)
    # A compiler that ignores the request (an option it does not know is a
    # warning for some) must not read as "no macro changes".
    set(${out} "NOT-ACCEPTED the compiler printed no predefined macro" PARENT_SCOPE)
    return()
  endif()
  list(SORT macros)
  set(${out} "${macros}" PARENT_SCOPE)
endfunction()

# shewchuk_fp_macro_changes(<out> <macros of the control> <macros of the row>)
# The differences as one line of text: "NAME: a -> b", "+NAME b", "-NAME a",
# or "none".
function(shewchuk_fp_macro_changes out control row)
  set(gone "${control}")
  set(come "${row}")
  if(row)
    list(REMOVE_ITEM gone ${row})
  endif()
  if(control)
    list(REMOVE_ITEM come ${control})
  endif()
  set(changes "")
  foreach(macro IN LISTS come)
    # "NAME VALUE", cut at the first space. (Not with a regular expression
    # anchored at "^": CMake applies it again to what is left behind a match.)
    string(FIND "${macro}" " " space)
    string(SUBSTRING "${macro}" 0 ${space} name)
    math(EXPR after "${space} + 1")
    string(SUBSTRING "${macro}" ${after} -1 value)
    set(redefined OFF)
    foreach(old IN LISTS gone)
      string(FIND "${old}" "${name} " position)
      if(position EQUAL 0)
        string(LENGTH "${name} " skip)
        string(SUBSTRING "${old}" ${skip} -1 before)
        list(REMOVE_ITEM gone "${old}")
        list(APPEND changes "${name}: ${before} -> ${value}")
        set(redefined ON)
      endif()
    endforeach()
    if(NOT redefined)
      list(APPEND changes "+${name} ${value}")
    endif()
  endforeach()
  foreach(old IN LISTS gone)
    list(APPEND changes "-${old}")
  endforeach()
  if(changes)
    string(REPLACE ";" ", " text "${changes}")
  else()
    set(text "none")
  endif()
  set(${out} "${text}" PARENT_SCOPE)
endfunction()

# shewchuk_fp_guard_verdict(<out> <cxx> <kind> <project source dir> <options>...)
# What src/predicates.cpp, as it is, does with these options:
#   "compiles"
#   "refused: <the messages of the guards that stopped it>"
#   "fails elsewhere: <first line of the compiler's message>"
# The guards say "the predicates ..." in an #error; the three that clang
# shows by no macro are the compiler's own messages: an error of its
# float_control pragma, and the diagnostic for a NaN or an infinity under
# options that exclude them. And the line of src/pragma_state.h that refuses
# a rounding direction: an array type with a negative size, under a name
# that says what was found.
function(shewchuk_fp_guard_verdict out cxx kind root)
  shewchuk_fp_compiler_modes(syntax_only print_macros include_flag "${kind}")
  execute_process(
    COMMAND "${cxx}" ${ARGN} ${syntax_only}
      "${include_flag}${root}/include" "${include_flag}${root}/src" "${root}/src/predicates.cpp"
    OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE result)
  if(result EQUAL 0)
    set(${out} "compiles" PARENT_SCOPE)
    return()
  endif()
  set(text "${output}${errors}")
  set(messages "")
  foreach(known
      "the predicates are not exact under fast-math style floating-point flags"
      "the predicates lose their contract for a NaN or infinite coordinate"
      "the predicates are not exact when the compiler may contract"
      "the predicates are only validated for IEEE 754 binary64 doubles"
      "the predicates need double arithmetic without extended precision"
      "'#pragma float_control(except, on)' is illegal when precise is disabled"
      "use of NaN is undefined behavior due to the currently enabled floating-point options"
      "use of infinity is undefined behavior due to the currently enabled floating-point options"
      "'shewchuk_refuses_fenv_round_or_eval_method' declared as an array with a negative size")
    string(FIND "${text}" "${known}" position)
    if(NOT position EQUAL -1)
      list(APPEND messages "\"${known}\"")
    endif()
  endforeach()
  if(messages)
    string(REPLACE ";" " and " joined "${messages}")
    set(${out} "refused: ${joined}" PARENT_SCOPE)
  else()
    string(REGEX MATCH "[^\r\n]*(error|Error)[^\r\n]*" first_error "${text}")
    string(REGEX REPLACE "[;\t]" " " first_error "${first_error}")
    set(${out} "fails elsewhere: ${first_error}" PARENT_SCOPE)
  endif()
endfunction()
