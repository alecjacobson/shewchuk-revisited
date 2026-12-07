// Reads pragma_state.h again, in a translation unit that has read it: one
// that puts back the pragma state it is compiled in, which is a source of the
// library.
//
// Included by the headers of the library (constants.h, filter_guard.h,
// integer_stage.h, fp_environment_bits.h), each behind the files it includes
// that are not the library's own, in the place of a blank line. Such a file
// can be one of a consuming project: a directory that the project gives every
// target (include_directories() in a directory above the library's, -I among
// its flags) is searched in front of the system's, and a float.h, a math.h
// or a string.h of such a directory is read where the standard library's is
// asked for, behind the first read of pragma_state.h. A pragma that it leaves
// in force reached the library's code that way (pragma_state.h, "THE
// HAZARD", has what was measured). So the state is put back, or refused,
// again behind every such file: no line of the library's code and no
// declaration of it stands between a file that is not the library's and a
// read of pragma_state.h. The two sources read it themselves where they
// include such files; this file is for the headers, which other translation
// units include too.
//
// In those (a test, the benchmark harness) it does nothing: they have not
// read pragma_state.h, their pragma state is their own, and a header of the
// library changes none of it. Nor in a build of the library with
// SHEWCHUK_PRAGMA_STATE_AS_FOUND (test only), which leaves the state as it
// finds it.
//
// No include guard, like pragma_state.h: it acts each time it is read.
#if defined(SHEWCHUK_PRAGMA_STATE_IS_PUT_BACK)
#include "pragma_state.h"
#endif
