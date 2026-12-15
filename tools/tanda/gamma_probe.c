// tools/tanda/gamma_probe.c: puts WindowServer's own gamma back on every display (identity formula, then ColorSync's),
// which reaches NVGFB's setGammaTable without changing what is on screen. 20-fbr.sh reads gamma-commits around it.
#include <ApplicationServices/ApplicationServices.h>
#include <stdio.h>
int main(void) {
    CGDirectDisplayID ids[8]; uint32_t n = 0;
    if (CGGetActiveDisplayList(8, ids, &n) || !n) { puts("no display"); return 1; }
    for (uint32_t i = 0; i < n; i++) {
        CGError e = CGSetDisplayTransferByFormula(ids[i], 0, 1, 1, 0, 1, 1, 0, 1, 1);
        printf("display %u: formula %d\n", ids[i], e);
    }
    usleep(300000);
    CGDisplayRestoreColorSyncSettings();
    return 0;
}
