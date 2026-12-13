// median.h - median filter used on each cycle's samples.

#pragma once

#include <stdint.h>

// Return the median of v[0..n-1]. n must be 1..9.
// NOTE: sorts the array in place (the caller's copy is reordered).
// For an even n it returns the upper of the two middle values.
float median_f(float *v, uint8_t n);
