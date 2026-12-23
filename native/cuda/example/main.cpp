// The example's program: runs the kernel on the card and checks every value by CPU.
//   CUDA_EXAMPLE PASS ...      exit 0
//   CUDA_EXAMPLE FAIL ...      exit 1: the card gave wrong values
//   CUDA_EXAMPLE REFUSED ...   exit 4: CUDA gave an error (on a Mac with no NVIDIA card: no device)
#include "kernels.h"
#include <cmath>
#include <cstdio>
#include <vector>
int main()
{
    const int n = 1 << 20; std::vector<float> x(n), y(n), r; char why[256] = ""; int bad = 0;
    for (int i = 0; i < n; i++) { x[i] = (float)(i % 977) * 0.25f; y[i] = (float)(i % 331); }
    r = y;
    if (example_axpy(3.0f, x.data(), r.data(), n, why, sizeof why)) { printf("CUDA_EXAMPLE REFUSED %s\n", why); return 4; }
    for (int i = 0; i < n; i++) if (std::fabs(r[i] - (3.0f * x[i] + std::sqrt(y[i]))) > 1e-3f) bad++;
    printf("CUDA_EXAMPLE %s %d of %d values right on %s\n", bad ? "FAIL" : "PASS", n - bad, n, example_device());
    return bad != 0;
}
