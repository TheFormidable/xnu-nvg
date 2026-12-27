/* SPDX-License-Identifier: GPL-3.0-only
 * B6 (Isaac 17-dic, card): a process with effective uid 0 may use the driver only when it is Apple's own: the kernel marks
 * it a platform binary (CS_PLATFORM_BINARY, with a valid signature) AND its executable is on the sealed system volume
 * (/System/ or /usr/, read-only). loginwindow is the case that needs it.
 * One exception (Isaac 27-dic 19:03Z): NVMetrics NVG's fan helper, only as the installed executable NVG_ROOT_FAN_EXE,
 * validly signed, with it and every folder above it (and its runtime's folders) owned and writable by root alone.
 * Every other root process is still refused.
 * nvg_root_refused(): 1 when this process must be refused for running as root, 0 otherwise. */
#ifndef NVG_ROOT_H
#define NVG_ROOT_H
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define NVG_ROOT_FAN_DIR "/Library/PrivilegedHelperTools/org.nvmetrics.nvg"
#define NVG_ROOT_FAN_EXE NVG_ROOT_FAN_DIR "/nvmetrics-fan-guard"

/* path: the process's executable; flags: its code signing status; lstat_fn: lstat (a parameter for the host test).
 * A symbolic link anywhere is neither a directory nor a regular file under lstat, so it is refused. */
static inline int nvg_root_fan_helper(const char *path, unsigned flags, int (*lstat_fn)(const char *, struct stat *))
{
    static const char *const dirs[] = { "/", "/Library", "/Library/PrivilegedHelperTools", NVG_ROOT_FAN_DIR,
                                        NVG_ROOT_FAN_DIR "/build", NVG_ROOT_FAN_DIR "/vendor-local" };
    struct stat st;
    if (!(flags & 0x00000001u /* CS_VALID */) || strcmp(path, NVG_ROOT_FAN_EXE)) return 0;
    for (unsigned i = 0; i < sizeof dirs / sizeof *dirs; i++)
        if (lstat_fn(dirs[i], &st) || !S_ISDIR(st.st_mode) || st.st_uid != 0 || (st.st_mode & 022)) return 0;
    return !lstat_fn(path, &st) && S_ISREG(st.st_mode) && st.st_uid == 0 && !(st.st_mode & 022);
}
#ifdef __APPLE__
#include <libproc.h>
int csops(pid_t pid, unsigned int ops, void *useraddr, size_t usersize);
static inline int nvg_root_fan_helper_self(void)
{
    unsigned int flags = 0;
    char path[PROC_PIDPATHINFO_MAXSIZE];
    if (csops(getpid(), 0 /* CS_OPS_STATUS */, &flags, sizeof flags)) return 0;
    if (proc_pidpath(getpid(), path, sizeof path) <= 0) return 0;
    return nvg_root_fan_helper(path, flags, lstat);
}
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
static inline int nvg_root_fan_helper_self(void) { return 0; }
#endif
static inline int nvg_root_refused(void)
{
    return geteuid() == 0 && !nvg_root_apple_platform() && !nvg_root_fan_helper_self();
}
#endif
