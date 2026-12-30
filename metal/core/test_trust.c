/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of nvg_trust.h: what is read from a shared folder. */
#include "nvg_trust.h"
#include <stdio.h>
#include <stdlib.h>

static int fails;
static void check(const char *what, const char *path, int want)
{
    const int fd = nvg_trusted_open(path);
    if ((fd >= 0) != want) { printf("FAIL %s\n", what); fails++; }
    if (fd >= 0) close(fd);
}

int main(void)
{
    char dir[] = "/tmp/nvg-trust-XXXXXX", f[256], l[256], h[256];
    if (!mkdtemp(dir)) return 2;
    snprintf(f, sizeof f, "%s/env.txt", dir);
    snprintf(l, sizeof l, "%s/link", dir);
    snprintf(h, sizeof h, "%s/hard", dir);
    check("missing", f, 0);
    const int fd = open(f, O_CREAT | O_WRONLY, 0644);
    if (fd < 0 || fchmod(fd, 0644)) return 2;
    close(fd);
    check("own file", f, 1);
    chmod(f, 0666); check("writable by others", f, 0);
    chmod(f, 0664); check("writable by the group", f, 0);
    chmod(f, 0644);
    if (symlink(f, l)) return 2;
    check("symbolic link", l, 0);
    if (link(f, h)) return 2;
    check("two names", h, 0);
    unlink(h);
    check("a folder", dir, 0);
    if (geteuid() == 0) {
        if (chown(f, 4242, 4242)) return 2;
        check("another user's file", f, 0);
    }
    unlink(f); unlink(l); rmdir(dir);
    printf("test_trust: %d failures\n", fails);
    return fails != 0;
}
