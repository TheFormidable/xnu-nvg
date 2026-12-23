// The example's CUDA library, as a C++ program sees it.
#pragma once
#include <cstddef>
// y[i] = a * x[i] + sqrt(y[i]) on the card, for n values. 0, or the CUDA error with the call that gave it in `why`.
int example_axpy(float a, const float *x, float *y, int n, char *why, size_t cap);
// The card's name, or "" when CUDA finds none.
const char *example_device();
