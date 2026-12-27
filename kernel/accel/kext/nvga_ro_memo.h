// SPDX-License-Identifier: GPL-3.0-only
// Surfaces whose pages could not be wired for writing. The copy engine's host registration asks for read and write, and
// XNU refuses it inside a wiring for reading only ("prepared read only" with a backtrace, up to ~2600 times a minute,
// reinicio16c and 17). The copy therefore wires for both (nvga_wire_for_copy) and only memory that really is read only
// is refused. A refused surface is not asked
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

// The wiring around one copy: read and write when the pages allow it, so that the host registration inside it can wire
// them again (26-dic: with a read-only wiring every page-on went through CPU staging, ~7 ms for 11 MiB, and the desktop
// fell to 30 frames/s next to the Dock). Memory that is read only gets the copy's own direction. wire() returns 0 when it
// wired; *dir is what it wired with (for complete).
static inline int nvga_wire_for_copy(struct nvga_ro_memo *m, uint64_t cookie, uint64_t now, int (*wire)(void *, int),
                                     void *md, int both, int one_way, int *dir)
{
    if (!nvga_ro_memo_has(m, cookie, now)) {
        *dir = both;
        if (!wire(md, both))
            return 0;
        nvga_ro_memo_add(m, cookie, now);
    }
    *dir = one_way;
    return wire(md, one_way);
}
