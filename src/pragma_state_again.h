// Reads pragma_state.h again, in a translation unit that has read it: one
// that puts back the pragma state it is compiled in, which is a source of the
// library.
//
// Included by the headers of the library (constants.h, filter_guard.h,
// integer_stage.h, fp_environment_bits.h), each behind the files it includes
// that are not the library's own, in the place of a blank line. Such a file
// can be one of a consuming project: a directory that the project gives every
// target (include_directories() in a directory above the library's, -I among
// its flags) is searched in front of the system's, and a float.h or a
// stdint.h of such a directory is read where the standard library's is
// asked for, behind the first read of pragma_state.h. A pragma that it leaves
// in force reached the library's code that way (pragma_state.h, "THE
// HAZARD", has what was measured). The same directory is searched in front
// of the project's own "include", so the file that is read where a header of
// the library asks for the public header, "shewchuk/predicates.h", can be
// the consumer's too: fp_environment_bits.h includes this file a second
// time, behind that include. So the state is put back, or refused, again
// behind every file that the include path decides on: no line of the
// library's code stands between such a file and a read of pragma_state.h.
// fp_environment.cpp and predicates.cpp read it themselves where they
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
