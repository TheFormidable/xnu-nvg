/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal P10 (F4, WindowServer on NVGMetal): what the compositor asks of the device, in the system log.
 *
 * F4 is measured, not guessed: in the K1 boot where WindowServer first runs on NVGMetal, the log has to say which
 * functions of QuartzCore, SkyLight and CoreImage the compositor asked for, with which function constants, and which
 * NVGMetal did not have. The refusals themselves are already logged with their reason (NVGMTLError); this adds the
 * requests, once each, so that the census of WindowServer comes from NVGMetal's own log and WindowServer itself is
 * never touched (no injected library, no changed binary or setting).
 *
 * Only in the compositor: a process called WindowServer running as a system account (uid < 500: root and
 * _windowserver), the same test NVGAccelerator uses for its compositor (NVGA-A4 §10). Any other process logs nothing
 * here. Read it with
 *   log show --last boot --predicate 'process == "WindowServer" AND eventMessage CONTAINS "NVGMetal: ws "'
 * Each line: "ws function NAME fc=VALUES" (the function exists) or "ws function NAME fc=VALUES: NOT IN THE LIBRARY". */
#import "NVGMTLInternal.h"
#include <string.h>
#include <unistd.h>

BOOL NVGMTLIsCompositor(void)
{
    static int is = -1;
    if (is < 0) {
        const char *me = getprogname();
        is = me && !strcmp(me, "WindowServer") && getuid() < 500;
    }
    return is == 1;
}

/* at most this many distinct requests are logged; past it one line says so (WindowServer asks for a few hundred) */
#define NVGMTL_WS_FUNCTIONS_MAX 4096

void NVGMTLNoteFunction(NSString *name, NSString *fc, BOOL found)
{
    if (!NVGMTLIsCompositor() || !name) return;
    static NSMutableSet<NSString *> *seen;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ seen = [NSMutableSet new]; });
    NSString *key = [NSString stringWithFormat:@"%@\x1f%@", name, fc ?: @""];
    BOOL first = NO, full = NO;
    @synchronized (seen) {
        if (![seen containsObject:key]) {
            if (seen.count < NVGMTL_WS_FUNCTIONS_MAX) { [seen addObject:key]; first = YES; }
            else if (seen.count == NVGMTL_WS_FUNCTIONS_MAX) { [seen addObject:@""]; full = YES; }
        }
    }
    if (full) NVGMTLLog("ws function census: %d distinct requests logged, no more", NVGMTL_WS_FUNCTIONS_MAX);
    if (!first) return;
    NVGMTLLog("ws function %s fc=%s%s", name.UTF8String, fc.length ? fc.UTF8String : "-", found ? "" : ": NOT IN THE LIBRARY");
}
