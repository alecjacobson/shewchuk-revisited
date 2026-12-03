// See ../src/sample.h. A header outside src/: its code is reported and not
// gated, as the inline wrappers of the project's public header are.
#pragma once

int sample_run(int argument);

inline int sample_api_run(int argument) { return sample_run(argument); }
inline int sample_api_unused(int argument) { return sample_run(argument) + 1; }
