/* SPDX-License-Identifier: GPL-3.0-only
 * B6 (Isaac 17-dic, card): a process with effective uid 0 may use the driver only when it is Apple's own: the kernel marks
 * it a platform binary (CS_PLATFORM_BINARY, with a valid signature) AND its executable is on the sealed system volume
 * (/System/ or /usr/, read-only). loginwindow is the case that needs it. Every other root process is still refused.
 * nvg_root_refused(): 1 when this process must be refused for running as root, 0 otherwise. */
#ifndef NVG_ROOT_H
#define NVG_ROOT_H
#include <string.h>
#include <unistd.h>
#ifdef __APPLE__
#include <libproc.h>
int csops(pid_t pid, unsigned int ops, void *useraddr, size_t usersize);
static inline int nvg_root_apple_platform(void)
{
    unsigned int flags = 0;
    if (csops(getpid(), 0 /* CS_OPS_STATUS */, &flags, sizeof flags)) return 0;
    if (!(flags & 0x04000000u /* CS_PLATFORM_BINARY */) || !(flags & 0x00000001u /* CS_VALID */)) return 0;
    char path[PROC_PIDPATHINFO_MAXSIZE];
    if (proc_pidpath(getpid(), path, sizeof path) <= 0) return 0;
    if (strstr(path, "/../") || strstr(path, "/./")) return 0;
    return !strncmp(path, "/System/", 8) || (!strncmp(path, "/usr/", 5) && strncmp(path, "/usr/local/", 11));
}
#else
static inline int nvg_root_apple_platform(void) { return 0; }
#endif
static inline int nvg_root_refused(void) { return geteuid() == 0 && !nvg_root_apple_platform(); }
#endif
