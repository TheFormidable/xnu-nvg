#include <CoreGraphics/CoreGraphics.h>
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>
/* solo lectura: la lista de modos que tiene WindowServer (SkyLight), incluidos los que CG no enseña */
int main(void) {
    void *h = dlopen("/System/Library/PrivateFrameworks/SkyLight.framework/SkyLight", RTLD_NOW);
    int (*num)(CGDirectDisplayID, int *) = dlsym(h, "SLSGetNumberOfDisplayModes");
    int (*cur)(CGDirectDisplayID, int *) = dlsym(h, "SLSGetCurrentDisplayMode");
    int (*desc)(CGDirectDisplayID, int, void *, int) = dlsym(h, "SLSGetDisplayModeDescriptionOfLength");
    if (!num || !desc) return puts("faltan funciones"), 1;
    CGDirectDisplayID d = CGMainDisplayID(); int n = 0, c = -1;
    num(d, &n); if (cur) cur(d, &c);
    printf("modos %d, actual idx %d\n", n, c);
    for (int i = 0; i < n; i++) {
        unsigned char b[0xD4]; memset(b, 0, sizeof b);
        if (desc(d, i, b, sizeof b)) continue;
        printf("%3d", i);
        for (int k = 0; k < 11; k++) { unsigned v; memcpy(&v, b + 4 * k, 4); printf(" %08x", v); }
        unsigned id; memcpy(&id, b + 0xA8, 4); printf(" | a8=%08x\n", id);
    }
    return 0;
}
