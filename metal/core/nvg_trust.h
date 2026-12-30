/* SPDX-License-Identifier: GPL-3.0-only */
/* Files that several users can reach (/Users/Shared) but that change what other processes do (env.txt reaches
 * WindowServer and root's platform processes): only a regular file, not a link, written by root or by the reader's own
 * user, and writable by nobody else, is read. */
#ifndef NVG_TRUST_H
#define NVG_TRUST_H
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

/* open for reading, or -1 (missing, or not to be trusted) */
static inline int nvg_trusted_open(const char *path)
{
    struct stat st;
    const int fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) return -1;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || (st.st_uid != 0 && st.st_uid != geteuid()) ||
        (st.st_mode & (S_IWGRP | S_IWOTH)) || st.st_nlink != 1) {
        close(fd);
        return -1;
    }
    return fd;
}
#endif
