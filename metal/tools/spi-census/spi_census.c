/* SPDX-License-Identifier: GPL-3.0-only
 *
 * SPI census (NVGMetal design 01 §2.2): records which Objective-C messages Apple's frameworks send to the Metal plugin
 * in a real process, so NVGMetal's frontal can be written from observed behaviour instead of from the reference driver's code.
 *
 * Injected with DYLD_INSERT_LIBRARIES into one ordinary user process (MetalTest, a SwiftUI app, Safari's GPU process
 * when allowed). With NVG_SPI_CENSUS=1 it turns on libobjc's own message log (instrumentObjcMessageSends), which
 * writes one line per message to /tmp/msgSends-<pid>; aggregate.py keeps only receivers of the plugin's classes and of
 * Apple's MTLIOAccel* bases and counts them. It reads nothing from the GPU and changes no behaviour of the plugin.
 *
 * Refuses: root, WindowServer, and any process without NVG_SPI_CENSUS=1. NVG_SPI_CENSUS_SECONDS (default 30) stops the
 * log after that many seconds, because the log grows with every message the process sends.
 *
 * Build (macOS): xcrun clang -arch x86_64 -dynamiclib -O2 -Wall -Wextra -Werror spi_census.c -lobjc -o libnvg_spi_census.dylib
 * Status: written in the cloud, not yet built or run on the Mac. */
#include <dispatch/dispatch.h>
#include <objc/objc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

extern void instrumentObjcMessageSends(BOOL flag);   /* libobjc debugging export */
extern const char *getprogname(void);

__attribute__((constructor)) static void nvg_spi_census_start(void)
{
    const char *on = getenv("NVG_SPI_CENSUS");
    if (!on || strcmp(on, "1")) return;
    if (geteuid() == 0 || !strcmp(getprogname(), "WindowServer")) {
        fprintf(stderr, "NVG_SPI_CENSUS refused in %s (root or WindowServer)\n", getprogname());
        return;
    }
    const char *s = getenv("NVG_SPI_CENSUS_SECONDS");
    long seconds = s ? strtol(s, NULL, 10) : 30;
    if (seconds <= 0 || seconds > 3600) seconds = 30;
    fprintf(stderr, "NVG_SPI_CENSUS on in %s pid %d for %ld s -> /tmp/msgSends-%d\n", getprogname(), getpid(), seconds, getpid());
    instrumentObjcMessageSends(YES);
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, seconds * (int64_t)NSEC_PER_SEC),
                   dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        instrumentObjcMessageSends(NO);
        fprintf(stderr, "NVG_SPI_CENSUS off in pid %d\n", getpid());
    });
}
