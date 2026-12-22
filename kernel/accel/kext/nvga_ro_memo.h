// SPDX-License-Identifier: Apache-2.0
// Surfaces whose pages could not be wired for writing. A page-on wires the IOSurface for reading only (a4_copy_rows),
// and the copy engine's host registration inside it then asks for read and write: XNU refuses and prints "prepared read
// only" with a backtrace, on every copy (up to ~2600 times a minute, reinicio16c and 17). A refused surface is not asked
// again for NVGA_RO_MEMO_NS; a page-off, which wires it for writing, forgets it. A racing caller costs at most one more
// message or one more copy through staging.
#pragma once
#include <stdint.h>

#define NVGA_RO_MEMO_SLOTS 64u
#define NVGA_RO_MEMO_NS 60000000000ull

struct nvga_ro_memo {
    struct { uint64_t cookie, at; } e[NVGA_RO_MEMO_SLOTS];
};

static inline int nvga_ro_memo_has(const struct nvga_ro_memo *m, uint64_t cookie, uint64_t now)
{
    for (uint32_t i = 0; i < NVGA_RO_MEMO_SLOTS; i++)
        if (m->e[i].cookie == cookie)
            return now - m->e[i].at < NVGA_RO_MEMO_NS;
    return 0;
}

// 1: not remembered until now (worth a log line)
static inline int nvga_ro_memo_add(struct nvga_ro_memo *m, uint64_t cookie, uint64_t now)
{
    uint32_t v = 0;
    for (uint32_t i = 0; i < NVGA_RO_MEMO_SLOTS; i++) {
        if (m->e[i].cookie == cookie) { m->e[i].at = now; return 0; }
        if (m->e[v].cookie && (!m->e[i].cookie || m->e[i].at < m->e[v].at))
            v = i;
    }
    m->e[v].cookie = cookie;
    m->e[v].at = now;
    return 1;
}

static inline void nvga_ro_memo_forget(struct nvga_ro_memo *m, uint64_t cookie)
{
    for (uint32_t i = 0; i < NVGA_RO_MEMO_SLOTS; i++)
        if (m->e[i].cookie == cookie)
            m->e[i].cookie = 0;
}
