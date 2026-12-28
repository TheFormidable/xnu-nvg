/* test_place.c: the placement chain of nvg_place.h with a fake card. SPDX-License-Identifier: GPL-3.0-only
 * cc -std=c11 -Wall -Wextra -Werror -o /tmp/test_place metal/core/test_place.c && /tmp/test_place */
#include <stdio.h>
#include <string.h>
#include "nvg_place.h"

enum { VRAM = 1, SYS = 0 };
struct card {
    int gate, vram_allocs_ok, sys_allocs_ok;   /* how many allocations of each kind succeed (-1: all) */
    int vram_binds_ok, sys_binds_ok;           /* how many binds of each kind succeed (-1: all) */
    int rooms, frees, live, room_frees_vram, bind_fails;   /* room_frees_vram: after a room, VRAM allocations succeed; bind_fails: the first binds fail */
    char log[256];
};
static void note(struct card *c, const char *s) { strncat(c->log, s, sizeof c->log - strlen(c->log) - 1); }
static int take(int *n) { if (*n < 0) return 1; if (*n == 0) return 0; (*n)--; return 1; }
static int dl(void *x, uint32_t t) { (void)x; return t == VRAM; }
static int gate(void *x, uint32_t t, uint64_t s) { (void)t; (void)s; return ((struct card *)x)->gate; }
static int sys_type(void *x) { (void)x; return SYS; }
static int alloc(void *x, uint32_t t, struct nvg_place_alloc *a)
{
    struct card *c = x;
    note(c, t == VRAM ? "aV " : "aS ");
    if (!take(t == VRAM ? &c->vram_allocs_ok : &c->sys_allocs_ok)) return NVG_PLACE_OOM;
    memset(a, 0, sizeof *a); a->type = t; a->al.memory = 1; c->live++;
    return 0;
}
static void fr(void *x, struct nvg_place_alloc *a) { struct card *c = x; (void)a; c->frees++; c->live--; note(c, "f "); }
static int bind(void *x, const struct nvg_place_alloc *a)
{
    struct card *c = x;
    note(c, a->type == VRAM ? "bV " : "bS ");
    if (c->bind_fails > 0) { c->bind_fails--; return NVG_PLACE_OOM; }
    return take(a->type == VRAM ? &c->vram_binds_ok : &c->sys_binds_ok) ? 0 : NVG_PLACE_OOM;
}
static void room(void *x) { struct card *c = x; c->rooms++; note(c, "R "); if (c->room_frees_vram) c->vram_allocs_ok = -1; }

static int fails;
static void check(const char *name, int ok) { if (!ok) fails++; printf("%s: %s\n", ok ? "ok" : "FAIL", name); }

static struct nvg_place_result run(struct card *c, uint32_t type, struct nvg_place_alloc *a)
{
    struct nvg_place_ops o = { c, dl, gate, sys_type, alloc, fr, bind, room };
    return nvg_place(&o, type, 1 << 20, a);
}

int main(void)
{
    struct nvg_place_alloc a;
    struct card c;
    struct nvg_place_result r;

    c = (struct card){ 0, -1, -1, -1, -1, 0, 0, 0, 0, 0, "" };
    r = run(&c, VRAM, &a);
    check("room: video memory, one allocation and one bind", !r.err && a.type == VRAM && r.why == NVG_PLACE_VRAM && !strcmp(c.log, "aV bV ") && c.live == 1);

    c = (struct card){ 1, -1, -1, -1, -1, 0, 0, 0, 0, 0, "" };
    r = run(&c, VRAM, &a);
    check("gated: system memory, video memory never asked", !r.err && a.type == SYS && r.why == NVG_PLACE_SYS_GATE && !strcmp(c.log, "aS bS "));

    c = (struct card){ 1, -1, 0, -1, -1, 0, 0, 0, 0, 0, "" };
    r = run(&c, VRAM, &a);
    check("gated and system memory refused: video memory after all", !r.err && a.type == VRAM && r.why == NVG_PLACE_VRAM && !strcmp(c.log, "aS aV bV "));

    c = (struct card){ 0, 0, -1, -1, -1, 0, 0, 0, 0, 0, "" };
    c.room_frees_vram = 1;
    r = run(&c, VRAM, &a);
    check("video refused, room made: video memory again before system memory", !r.err && a.type == VRAM && c.rooms == 1 && !strcmp(c.log, "aV R aV bV "));

    c = (struct card){ 0, 0, -1, -1, -1, 0, 0, 0, 0, 0, "" };
    r = run(&c, VRAM, &a);
    check("video refused even after room: system memory (VRAM refused it)", !r.err && a.type == SYS && r.why == NVG_PLACE_SYS_REFUSED && !strcmp(c.log, "aV R aV aS bS "));

    c = (struct card){ 0, -1, -1, 0, -1, 0, 0, 0, 0, 0, "" };
    r = run(&c, VRAM, &a);
    check("bind -2 in video: room, the same bind, then system memory and the first allocation freed",
          !r.err && a.type == SYS && r.why == NVG_PLACE_SYS_BIND && !strcmp(c.log, "aV bV R bV aS bS f ") && c.live == 1);

    c = (struct card){ 0, -1, -1, -1, -1, 0, 0, 0, 0, 0, "" };
    c.bind_fails = 1;
    r = run(&c, VRAM, &a);
    check("bind -2 once: after the room the same bind succeeds, nothing moves", !r.err && a.type == VRAM && r.why == NVG_PLACE_VRAM &&
          !strcmp(c.log, "aV bV R bV ") && c.live == 1);

    c = (struct card){ 1, -1, -1, -1, 0, 0, 0, 0, 0, 0, "" };
    r = run(&c, VRAM, &a);
    check("gated, bind -2 in system memory: room, the same bind, then video memory", !r.err && a.type == VRAM && r.why == NVG_PLACE_VRAM_BIND &&
          !strcmp(c.log, "aS bS R bS aV bV f ") && c.live == 1);

    c = (struct card){ 0, -1, -1, 0, 0, 0, 0, 0, 0, 0, "" };
    r = run(&c, VRAM, &a);
    check("binds refused everywhere: the resource fails and nothing stays allocated", r.err == NVG_PLACE_OOM && c.live == 0);

    c = (struct card){ 0, 0, 0, -1, -1, 0, 0, 0, 0, 0, "" };
    r = run(&c, VRAM, &a);
    check("no memory anywhere: the driver's error, nothing allocated", r.err == NVG_PLACE_OOM && c.live == 0 && r.tried_sys && r.tried_vram);

    c = (struct card){ 1, -1, -1, -1, -1, 0, 0, 0, 0, 0, "" };
    r = run(&c, SYS, &a);
    check("a host type is placed as asked, never gated", !r.err && a.type == SYS && r.why == NVG_PLACE_HOST && !strcmp(c.log, "aS bS "));

    printf("test_place: %s\n", fails ? "FAIL" : "PASS");
    return fails != 0;
}
