/* SPDX-License-Identifier: GPL-3.0-only */
/* __nvcc_device_query: the architectures of the cards in this Mac, for nvcc -arch=native: "120" for an RTX 50, "90,120" for
 * two kinds. Nothing on standard output and an exit status of 1 when no card answers. */
#include <stdio.h>
int cuInit(unsigned); int cuDeviceGetCount(int *); int cuDeviceGet(int *, int); int cuDeviceGetAttribute(int *, int, int);
enum { COMPUTE_MAJOR = 75, COMPUTE_MINOR = 76 };   /* CU_DEVICE_ATTRIBUTE_COMPUTE_CAPABILITY_MAJOR and _MINOR */
int main(void)
{
    int seen[64], n = 0, count = 0, e = cuInit(0);
    if (!e) e = cuDeviceGetCount(&count);
    for (int i = 0; !e && i < count; i++) {
        int dev = 0, major = 0, minor = 0;
        if ((e = cuDeviceGet(&dev, i)) || (e = cuDeviceGetAttribute(&major, COMPUTE_MAJOR, dev)) || (e = cuDeviceGetAttribute(&minor, COMPUTE_MINOR, dev))) break;
        const int arch = major * 10 + minor; int j = 0;
        while (j < n && seen[j] != arch) j++;
        if (j == n && n < 64) { printf("%s%d", n ? "," : "", arch); seen[n++] = arch; }
    }
    if (n) return putchar('\n'), 0;
    fprintf(stderr, "__nvcc_device_query: no NVIDIA card answers (CUDA error %d)\n", e);
    return 1;
}
