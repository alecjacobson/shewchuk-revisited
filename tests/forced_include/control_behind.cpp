// The control of the rows of library.forced_include whose pragma is not in a
// file that a flag includes in front of the source but in a header that the
// source reads itself: a file of a directory that stands in front of the
// system's, in the place of a header of the standard library (the rows named
// "directory-...", cmake/CheckForcedInclude.cmake).
//
// The functions of control.cpp, behind the headers of the standard library
// that the rows put such a file in front of, and behind the public header
// of the library, which the sources ask for by the same name and find on
// the include path too ("directory-public-header-..."). Like control.cpp it
// has not the lines of src/pragma_state.h, so what such a file leaves in
// force holds for its functions: its object must change with the file. That
// shows two things at once: the directory is searched in front of the
// system's and of the project's own, so the file was read where the
// library's sources read it too, and its pragma acts for this target with
// these flags.
#include <cfloat>
#include <climits>
#include <cstdint>
#if defined(__x86_64__) || defined(_M_X64) || (defined(__i386__) && defined(__SSE2_MATH__))
#include <xmmintrin.h>  // where src/fp_environment.cpp includes it
#endif
#include "shewchuk/predicates.h"  // as src/predicates.cpp and src/fp_environment_bits.h name it
#include "control.cpp"
