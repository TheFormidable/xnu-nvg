/* SPDX-License-Identifier: GPL-3.0-only
 * Provenance: NVGA A8 (2508c38b:docs/historico/diseno/NVGA-A8-sala-limpia.md §11), written from the clean-room specification (spec 08 §1-§3)
 * only.
 *
 * Host test of kext/nvga_fam_fbreg_core.c: the head table, the registration walk with each of its stops, giving the
 * count back after a NULL pipe, the arming decision and the four levels, over a model of the family's display machine
 * (its count, its pipe table and the framebuffer of each pipe). Exit 0 when every check passed.
 */
#include <stdio.h>
#include <string.h>
#include "nvga_fam_fbreg_core.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ---- the family's display machine, modelled ---- */

enum { FAM_NORMAL, FAM_NULL_PIPE, FAM_NO_GROW, FAM_JUMP, FAM_OTHER_FB, FAM_LOSE_COUNT };
#define FAM_PIPES 16

static int pipe_objs[FAM_PIPES];   /* pipe identities */
static int fb_objs[8];             /* framebuffer identities */
#define FB(i) ((void *) &fb_objs[i])

struct fam {
    uint32_t count;
    void *pipes[FAM_PIPES];
    void *pipe_drives[FAM_PIPES];
    int count_known, set_known, pipes_known, pipe_fb_known;
    int set_lies;                  /* set_count answers 0 but writes nothing */
    int next[8], nnext;            /* behaviour of the next found() calls, FAM_NORMAL after them */
    int lost;                      /* FAM_LOSE_COUNT happened: the count reads as unknown from then on */
    uint32_t sweep_finds;          /* framebuffers the family's own sweep counts (level 2) */
    int found_calls, mode_changes, rescans, set_calls, count_calls;
    uint32_t last_set;
    char log[1024];
};

static void say(struct fam *f, const char *w)
{
    size_t n = strlen(f->log);
    if (n + strlen(w) + 2 < sizeof(f->log)) {
        if (n)
            f->log[n++] = ' ';
        strcpy(f->log + n, w);
    }
}

static int fam_count(void *ctx, uint32_t *n)
{
    struct fam *f = ctx;
    f->count_calls++;
    say(f, "count");
    if (!f->count_known || f->lost)
        return -1;
    *n = f->count;
    return 0;
}

static int fam_set_count(void *ctx, uint32_t n)
{
    struct fam *f = ctx;
    f->set_calls++;
    f->last_set = n;
    say(f, "set");
    if (!f->set_known)
        return -1;
    if (!f->set_lies)
        f->count = n;
    return 0;
}

static void fam_found(void *ctx, void *fb)
{
    struct fam *f = ctx;
    f->found_calls++;
    say(f, "found");
    int how = FAM_NORMAL;
    if (f->nnext) {
        how = f->next[0];
        memmove(f->next, f->next + 1, sizeof(f->next) - sizeof(f->next[0]));
        f->nnext--;
    }
    if (how == FAM_NO_GROW)
        return;
    uint32_t i = f->count;
    /* the family stores whatever newDisplayPipe gave, NULL included, and counts the framebuffer anyway */
    f->pipes[i] = how == FAM_NULL_PIPE ? NULL : &pipe_objs[i];
    f->pipe_drives[i] = how == FAM_OTHER_FB ? FB(7) : fb;
    f->count++;
    if (how == FAM_JUMP) {
        f->pipes[i + 1] = &pipe_objs[i + 1];
        f->pipe_drives[i + 1] = fb;
        f->count++;
    }
    if (how == FAM_LOSE_COUNT)
        f->lost = 1;
}

static int fam_pipe_at(void *ctx, uint32_t i, void **pipe)
{
    struct fam *f = ctx;
    say(f, "pipe");
    if (!f->pipes_known || i >= FAM_PIPES)
        return -1;
    *pipe = f->pipes[i];
    return 0;
}

static int fam_pipe_fb(void *ctx, void *pipe, void **fb)
{
    struct fam *f = ctx;
    say(f, "pipefb");
    if (!f->pipe_fb_known)
        return -1;
    for (int i = 0; i < FAM_PIPES; i++)
        if (pipe == &pipe_objs[i]) {
            *fb = f->pipe_drives[i];
            return 0;
        }
    *fb = NULL;
    return 0;
}

static void fam_rescan(void *ctx)
{
    struct fam *f = ctx;
    f->rescans++;
    say(f, "rescan");
    for (uint32_t k = 0; k < f->sweep_finds; k++) {
        f->pipes[f->count] = &pipe_objs[f->count];
        f->pipe_drives[f->count] = FB(6);
        f->count++;
    }
}

static void fam_mode_change(void *ctx)
{
    struct fam *f = ctx;
    f->mode_changes++;
    say(f, "mode");
    /* a broadcast over the table: a NULL pipe here is the panic the registration must never leave behind */
    for (uint32_t i = 0; i < f->count && i < FAM_PIPES; i++)
        CHECK(f->pipes[i] != NULL);
}

static void fam_init(struct fam *f, struct nvga_fbreg_ops *ops, struct nvga_fbreg *r)
{
    memset(f, 0, sizeof(*f));
    f->count_known = f->set_known = f->pipes_known = f->pipe_fb_known = 1;
    ops->ctx = f;
    ops->count = fam_count;
    ops->set_count = fam_set_count;
    ops->found = fam_found;
    ops->pipe_at = fam_pipe_at;
    ops->pipe_fb = fam_pipe_fb;
    ops->rescan = fam_rescan;
    ops->mode_change = fam_mode_change;
    memset(r, 0, sizeof(*r));
}

/* ---- tests ---- */

static void test_publish(void)
{
    struct nvga_fbreg r;
    memset(&r, 0, sizeof(r));
    CHECK(nvga_fbreg_primary(&r) == NULL);
    CHECK(nvga_fbreg_publish(&r, NULL, 0) == NVGA_FBREG_PUB_NULL && r.published == 0);
    CHECK(nvga_fbreg_publish(&r, FB(0), 0) == NVGA_FBREG_PUB_STORED && r.published == 1u);
    CHECK(nvga_fbreg_primary(&r) == FB(0));
    /* the first one keeps the slot */
    CHECK(nvga_fbreg_publish(&r, FB(1), 0) == NVGA_FBREG_PUB_DUPLICATE && r.slot[0].fb == FB(0) && r.st.duplicates == 1);
    CHECK(nvga_fbreg_publish(&r, FB(0), 0) == NVGA_FBREG_PUB_AGAIN && r.st.again == 1 && r.st.published == 1);
    /* the last head and one past it; a huge index does not wrap */
    CHECK(nvga_fbreg_publish(&r, FB(3), NVGA_FBREG_HEADS - 1) == NVGA_FBREG_PUB_STORED && r.published == 0x9u);
    CHECK(nvga_fbreg_publish(&r, FB(4), NVGA_FBREG_HEADS) == NVGA_FBREG_PUB_OUT_OF_RANGE);
    CHECK(nvga_fbreg_publish(&r, FB(4), 0x100000000ull) == NVGA_FBREG_PUB_OUT_OF_RANGE);
    CHECK(nvga_fbreg_publish(&r, FB(4), ~0ull) == NVGA_FBREG_PUB_OUT_OF_RANGE && r.st.out_of_range == 3);
    CHECK(r.published == 0x9u && r.piped == 0);
    /* only head 0 is the primary, whatever else is published */
    struct nvga_fbreg q;
    memset(&q, 0, sizeof(q));
    CHECK(nvga_fbreg_publish(&q, FB(2), 2) == NVGA_FBREG_PUB_STORED && nvga_fbreg_primary(&q) == NULL);
    for (uint32_t s = 0; s <= NVGA_FBREG_STATUS_COUNT; s++)
        CHECK(nvga_fbreg_status_name(s) != NULL && nvga_fbreg_status_name(s)[0]);
    CHECK(strcmp(nvga_fbreg_status_name(NVGA_FBREG_STATUS_COUNT), "?") == 0);
}

/* spec 08, acceptance 1: one monitor; after level 3, one head registered and piped, count 1, armed */
static void test_one_monitor(void)
{
    struct fam f; struct nvga_fbreg_ops ops; struct nvga_fbreg r;
    fam_init(&f, &ops, &r);
    nvga_fbreg_publish(&r, FB(0), 0);
    struct nvga_fbreg_result x = nvga_fbreg_level(&r, &ops, 3, 1);
    CHECK(x.ior == NVGA_IOR_SUCCESS && x.status == NVGA_FBREG_DONE);
    CHECK(x.before == 0 && x.after == 1 && f.count == 1);
    CHECK(x.did == (NVGA_FBREG_DID_REGISTER | NVGA_FBREG_DID_ARM));
    CHECK(r.published == 1 && r.piped == 1 && r.armed == 1 && f.mode_changes == 1 && r.st.arms == 1);
    CHECK(strcmp(f.log, "count found count pipe pipefb count pipe pipefb mode") == 0);
    /* writing 3 again: nothing new to register, so the mode change is delivered again, and nothing is re-registered */
    f.log[0] = 0;
    x = nvga_fbreg_level(&r, &ops, 3, 1);
    CHECK(x.did == (NVGA_FBREG_DID_REGISTER | NVGA_FBREG_DID_REDELIVER) && x.before == 1 && x.after == 1);
    CHECK(f.found_calls == 1 && f.mode_changes == 2 && r.st.arms == 1 && r.st.redeliveries == 1);
    CHECK(strcmp(f.log, "count count pipe pipefb mode") == 0);
    /* level 1 with nothing new: no mode change at all */
    x = nvga_fbreg_level(&r, &ops, 1, 1);
    CHECK(x.did == NVGA_FBREG_DID_REGISTER && f.mode_changes == 2);
    CHECK(r.last_level == 1 && r.last_status == NVGA_FBREG_DONE);
}

/* spec 08, acceptance 2: a second monitor after arming is published at once and gets its pipe at the next level 3 */
static void test_second_monitor(void)
{
    struct fam f; struct nvga_fbreg_ops ops; struct nvga_fbreg r;
    fam_init(&f, &ops, &r);
    nvga_fbreg_publish(&r, FB(0), 0);
    nvga_fbreg_level(&r, &ops, 3, 1);
    CHECK(r.armed && f.count == 1);
    CHECK(nvga_fbreg_publish(&r, FB(1), 1) == NVGA_FBREG_PUB_STORED);
    CHECK(r.published == 3u && r.piped == 1u && f.count == 1 && f.found_calls == 1);   /* no pipe until level 3 */
    struct nvga_fbreg_result x = nvga_fbreg_level(&r, &ops, 3, 1);
    CHECK(x.before == 1 && x.after == 2 && (x.did & NVGA_FBREG_DID_ARM) && !(x.did & NVGA_FBREG_DID_REDELIVER));
    CHECK(r.piped == 3u && f.pipe_drives[1] == FB(1) && f.mode_changes == 2 && r.st.arms == 2);
}

/* an empty slot ends the walk, so that no later head takes another head's pipe number */
static void test_stop_at_empty(void)
{
    struct fam f; struct nvga_fbreg_ops ops; struct nvga_fbreg r;
    fam_init(&f, &ops, &r);
    nvga_fbreg_publish(&r, FB(0), 0);
    nvga_fbreg_publish(&r, FB(2), 2);
    nvga_fbreg_publish(&r, FB(3), 3);
    uint32_t b = 9, a = 9;
    CHECK(nvga_fbreg_register(&r, &ops, 1, &b, &a) == NVGA_FBREG_DONE && b == 0 && a == 1);
    CHECK(r.piped == 1u && f.found_calls == 1 && f.count == 1);
    nvga_fbreg_publish(&r, FB(1), 1);
    CHECK(nvga_fbreg_register(&r, &ops, 1, &b, &a) == NVGA_FBREG_DONE && b == 1 && a == 4);
    CHECK(r.piped == 0xfu && f.found_calls == 4);
    /* each pipe drives its own head's framebuffer, in head order */
    for (int i = 0; i < 4; i++)
        CHECK(f.pipe_drives[i] == FB(i));
    /* without head 0 nothing is registered, whatever else is there */
    fam_init(&f, &ops, &r);
    nvga_fbreg_publish(&r, FB(1), 1);
    CHECK(nvga_fbreg_register(&r, &ops, 1, &b, &a) == NVGA_FBREG_NO_PRIMARY && f.found_calls == 0 && f.count_calls == 0);
    CHECK(b == 0 && a == 0);
    /* without a display machine either */
    nvga_fbreg_publish(&r, FB(0), 0);
    CHECK(nvga_fbreg_register(&r, &ops, 0, &b, &a) == NVGA_FBREG_NO_MACHINE && f.found_calls == 0 && f.count_calls == 0);
    CHECK(nvga_fbreg_register(&r, &ops, 1, NULL, NULL) == NVGA_FBREG_DONE && r.piped == 3u);
}

/* the count cannot be read (the family's field unknown): found_framebuffer is never called */
static void test_count_unknown(void)
{
    struct fam f; struct nvga_fbreg_ops ops; struct nvga_fbreg r;
    fam_init(&f, &ops, &r);
    f.count_known = 0;
    nvga_fbreg_publish(&r, FB(0), 0);
    struct nvga_fbreg_result x = nvga_fbreg_level(&r, &ops, 1, 1);
    CHECK(x.status == NVGA_FBREG_COUNT_UNKNOWN && f.found_calls == 0 && f.mode_changes == 0 && !r.armed);
    x = nvga_fbreg_level(&r, &ops, 2, 1);
    CHECK(x.status == NVGA_FBREG_COUNT_UNKNOWN && f.rescans == 0 && f.mode_changes == 0);
    /* Unknown count is not authority to broadcast. */
    x = nvga_fbreg_level(&r, &ops, 3, 1);
    CHECK(x.status == NVGA_FBREG_COUNT_UNKNOWN && x.did == NVGA_FBREG_DID_REGISTER);
    CHECK(f.found_calls == 0 && f.mode_changes == 0 && !r.armed && !r.poisoned);
    x = nvga_fbreg_level(&r, &ops, 4, 1);
    CHECK(x.did == NVGA_FBREG_DID_REGISTER && f.mode_changes == 0 && r.last_level == 4);
}

/* spec 08, acceptance 3: newDisplayPipe gives NULL; the count goes back and the next mode change finds no NULL pipe */
static void test_null_pipe_rollback(void)
{
    struct fam f; struct nvga_fbreg_ops ops; struct nvga_fbreg r;
    fam_init(&f, &ops, &r);
    nvga_fbreg_publish(&r, FB(0), 0);
    nvga_fbreg_publish(&r, FB(1), 1);
    f.next[f.nnext++] = FAM_NULL_PIPE;
    struct nvga_fbreg_result x = nvga_fbreg_level(&r, &ops, 1, 1);
    CHECK(x.status == NVGA_FBREG_PIPE_NULL && x.before == 0 && x.after == 0);
    CHECK(f.count == 0 && f.set_calls == 1 && f.last_set == 0 && f.found_calls == 1);   /* head 1 not tried */
    CHECK(r.slot[0].registered == 0 && r.piped == 0 && !r.poisoned && !r.armed && f.mode_changes == 0);
    CHECK(r.st.rollbacks == 1 && r.st.pipe_null == 1);
    CHECK(strcmp(f.log, "count found count pipe set count") == 0);
    /* the next mode change (level 3) is safe, and the next walk registers the head at the same position */
    x = nvga_fbreg_level(&r, &ops, 3, 1);
    CHECK(x.status == NVGA_FBREG_DONE && f.count == 2 && r.piped == 3u && r.armed && f.mode_changes == 1);
    /* the same with heads already registered: the count goes back to its value before this head, not to 0 */
    f.log[0] = 0;
    nvga_fbreg_publish(&r, FB(2), 2);
    f.next[f.nnext++] = FAM_NULL_PIPE;
    x = nvga_fbreg_level(&r, &ops, 3, 1);
    CHECK(x.status == NVGA_FBREG_PIPE_NULL && f.count == 2 && f.last_set == 2 && x.before == 2 && x.after == 2);
    CHECK(x.did == (NVGA_FBREG_DID_REGISTER | NVGA_FBREG_DID_REDELIVER) && f.mode_changes == 2);
}

/* the count cannot be written: the NULL pipe stays; nothing more is registered and NVGA delivers no mode change */
static void test_null_pipe_refused(void)
{
    struct fam f; struct nvga_fbreg_ops ops; struct nvga_fbreg r;
    for (int lies = 0; lies < 2; lies++) {
        fam_init(&f, &ops, &r);
        if (lies)
            f.set_lies = 1;            /* answers 0 and writes nothing: caught by reading the count back */
        else
            f.set_known = 0;
        nvga_fbreg_publish(&r, FB(0), 0);
        f.next[f.nnext++] = FAM_NULL_PIPE;
        struct nvga_fbreg_result x = nvga_fbreg_level(&r, &ops, 3, 1);
        CHECK(x.status == NVGA_FBREG_ROLLBACK_REFUSED && r.poisoned && r.slot[0].registered);
        CHECK(x.before == 0 && x.after == 1 && f.count == 1);
        CHECK(!r.armed && f.mode_changes == 0 && x.did == NVGA_FBREG_DID_REGISTER);   /* neither armed nor redelivered */
        CHECK(!nvga_fbreg_should_arm(&r, 0, 1) && r.st.rollback_refused == 1);
        nvga_fbreg_publish(&r, FB(1), 1);
        for (uint32_t lv = 1; lv <= 4; lv++) {
            x = nvga_fbreg_level(&r, &ops, lv, 1);
            CHECK(x.ior == NVGA_IOR_SUCCESS && x.status == NVGA_FBREG_POISONED && x.did == 0);
        }
        CHECK(nvga_fbreg_register(&r, &ops, 1, NULL, NULL) == NVGA_FBREG_POISONED);
        CHECK(f.found_calls == 1 && f.mode_changes == 0 && f.rescans == 0 && r.last_status == NVGA_FBREG_POISONED);
    }
}

/* found_framebuffer that does not count, or counts twice; a pipe for another framebuffer; unknown pipe facts */
static void test_walk_stops(void)
{
    struct fam f; struct nvga_fbreg_ops ops; struct nvga_fbreg r;
    uint32_t b, a;

    fam_init(&f, &ops, &r);
    nvga_fbreg_publish(&r, FB(0), 0);
    nvga_fbreg_publish(&r, FB(1), 1);
    f.next[f.nnext++] = FAM_NO_GROW;
    CHECK(nvga_fbreg_register(&r, &ops, 1, &b, &a) == NVGA_FBREG_COUNT_STUCK && b == 0 && a == 0);
    CHECK(!r.slot[0].registered && f.found_calls == 1 && f.set_calls == 0 && r.st.stuck == 1);
    CHECK(nvga_fbreg_register(&r, &ops, 1, &b, &a) == NVGA_FBREG_DONE && a == 2 && r.piped == 3u);   /* offered again */

    fam_init(&f, &ops, &r);
    nvga_fbreg_publish(&r, FB(0), 0);
    nvga_fbreg_publish(&r, FB(1), 1);
    f.next[f.nnext++] = FAM_JUMP;
    struct nvga_fbreg_result x = nvga_fbreg_level(&r, &ops, 1, 1);
    CHECK(x.status == NVGA_FBREG_COUNT_JUMP && x.before == 0 && x.after == 2 && r.slot[0].registered);
    CHECK(r.piped == 0 && f.found_calls == 1 && r.st.jumps == 1);
    CHECK(x.did == NVGA_FBREG_DID_REGISTER && !r.armed && r.poisoned);
    CHECK(nvga_fbreg_register(&r, &ops, 1, &b, &a) == NVGA_FBREG_POISONED && f.found_calls == 1);

    fam_init(&f, &ops, &r);
    nvga_fbreg_publish(&r, FB(0), 0);
    nvga_fbreg_publish(&r, FB(1), 1);
    f.next[f.nnext++] = FAM_OTHER_FB;
    CHECK(nvga_fbreg_register(&r, &ops, 1, &b, &a) == NVGA_FBREG_PIPE_OTHER_FB && b == 0 && a == 1);
    CHECK(r.slot[0].registered && r.piped == 0 && f.pipes[0] != NULL && f.set_calls == 0);   /* the pipe stays */
    CHECK(!nvga_fbreg_should_arm(&r, b, a));
    /* the next walk does not offer head 0 again and goes on with head 1 */
    CHECK(nvga_fbreg_register(&r, &ops, 1, &b, &a) == NVGA_FBREG_DONE && b == 1 && a == 2 && r.piped == 2u);
    CHECK(f.found_calls == 2 && r.st.other_fb == 1);

    fam_init(&f, &ops, &r);
    f.pipe_fb_known = 0;
    nvga_fbreg_publish(&r, FB(0), 0);
    nvga_fbreg_publish(&r, FB(1), 1);
    CHECK(nvga_fbreg_register(&r, &ops, 1, &b, &a) == NVGA_FBREG_PIPE_FB_UNKNOWN && a == 1 && r.slot[0].registered);
    CHECK(r.piped == 0 && !r.poisoned && f.found_calls == 1);

    fam_init(&f, &ops, &r);
    f.pipes_known = 0;
    nvga_fbreg_publish(&r, FB(0), 0);
    x = nvga_fbreg_level(&r, &ops, 3, 1);
    CHECK(x.status == NVGA_FBREG_PIPE_UNKNOWN && r.poisoned && r.slot[0].registered && f.set_calls == 0);
    CHECK(!r.armed && f.mode_changes == 0);

    fam_init(&f, &ops, &r);
    nvga_fbreg_publish(&r, FB(0), 0);
    f.next[f.nnext++] = FAM_LOSE_COUNT;
    x = nvga_fbreg_level(&r, &ops, 3, 1);
    CHECK(x.status == NVGA_FBREG_COUNT_UNKNOWN && r.poisoned && r.slot[0].registered && f.mode_changes == 0);
}

/* level 2: the family's own sweep, only with a count of 0 */
static void test_level2(void)
{
    struct fam f; struct nvga_fbreg_ops ops; struct nvga_fbreg r;
    fam_init(&f, &ops, &r);
    f.sweep_finds = 1;
    struct nvga_fbreg_result x = nvga_fbreg_level(&r, &ops, 2, 1);   /* no primary needed: it is the family's sweep */
    CHECK(x.status == NVGA_FBREG_DONE && x.before == 0 && x.after == 1 && f.rescans == 1);
    CHECK(x.did == NVGA_FBREG_DID_RESCAN && !r.armed && f.mode_changes == 0 && f.found_calls == 0);
    x = nvga_fbreg_level(&r, &ops, 2, 1);   /* count 1: no sweep, no arming */
    CHECK(x.did == 0 && f.rescans == 1 && f.mode_changes == 0 && x.before == 1 && x.after == 1);
    fam_init(&f, &ops, &r);
    x = nvga_fbreg_level(&r, &ops, 2, 1);   /* the sweep finds nothing */
    CHECK(x.did == NVGA_FBREG_DID_RESCAN && f.rescans == 1 && f.mode_changes == 0 && !r.armed);
    CHECK(strcmp(f.log, "count rescan count") == 0);
    fam_init(&f, &ops, &r);
    x = nvga_fbreg_level(&r, &ops, 2, 0);
    CHECK(x.status == NVGA_FBREG_NO_MACHINE && x.did == 0 && f.count_calls == 0);
}

static void test_levels(void)
{
    struct fam f; struct nvga_fbreg_ops ops; struct nvga_fbreg r;
    fam_init(&f, &ops, &r);
    nvga_fbreg_publish(&r, FB(0), 0);
    const uint32_t bad[] = { 0, 5, 6, 0xffffffffu };
    for (unsigned i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        struct nvga_fbreg_result x = nvga_fbreg_level(&r, &ops, bad[i], 1);
        CHECK(x.ior == NVGA_IOR_BAD_ARGUMENT && x.did == 0);
    }
    CHECK(f.log[0] == 0 && r.st.bad_levels == 4 && r.last_level == 0);
    /* without a display machine: nothing at any level */
    for (uint32_t lv = 1; lv <= 4; lv++) {
        struct nvga_fbreg_result x = nvga_fbreg_level(&r, &ops, lv, 0);
        CHECK(x.ior == NVGA_IOR_SUCCESS && x.status == NVGA_FBREG_NO_MACHINE && x.did == 0);
    }
    CHECK(f.log[0] == 0 && r.last_status == NVGA_FBREG_NO_MACHINE);
    /* level 3 without the primary: nothing registered, the mode change delivered again */
    fam_init(&f, &ops, &r);
    struct nvga_fbreg_result x = nvga_fbreg_level(&r, &ops, 3, 1);
    CHECK(x.status == NVGA_FBREG_NO_PRIMARY && x.did == NVGA_FBREG_DID_REGISTER);
    CHECK(f.found_calls == 0 && f.mode_changes == 0 && !r.armed);
    /* arming happens once per registration that grows the count: four heads one at a time, four arms */
    fam_init(&f, &ops, &r);
    for (uint32_t h = 0; h < NVGA_FBREG_HEADS; h++) {
        nvga_fbreg_publish(&r, FB(h), h);
        x = nvga_fbreg_level(&r, &ops, 1, 1);
        CHECK(x.before == h && x.after == h + 1 && (x.did & NVGA_FBREG_DID_ARM));
    }
    CHECK(r.st.arms == NVGA_FBREG_HEADS && f.mode_changes == (int) NVGA_FBREG_HEADS && r.piped == 0xfu);
    CHECK(r.st.levels == NVGA_FBREG_HEADS && r.st.registered == NVGA_FBREG_HEADS && r.st.piped == NVGA_FBREG_HEADS);
    /* should_arm alone */
    struct nvga_fbreg z;
    memset(&z, 0, sizeof(z));
    CHECK(!nvga_fbreg_should_arm(&z, 0, 1));
    z.piped = 1u;
    CHECK(nvga_fbreg_should_arm(&z, 0, 1) && nvga_fbreg_should_arm(&z, 1, 3));
    CHECK(!nvga_fbreg_should_arm(&z, 1, 1) && !nvga_fbreg_should_arm(&z, 2, 1));
    z.poisoned = 1;
    CHECK(!nvga_fbreg_should_arm(&z, 0, 1));
}

static void test_broadcast_revalidation(void)
{
    struct fam f; struct nvga_fbreg_ops ops; struct nvga_fbreg r;
    fam_init(&f, &ops, &r);
    nvga_fbreg_publish(&r, FB(0), 0);
    nvga_fbreg_publish(&r, FB(1), 1);
    CHECK(nvga_fbreg_level(&r, &ops, 3, 1).status == NVGA_FBREG_DONE);
    CHECK(f.mode_changes == 1);
    f.pipes[1] = NULL;
    CHECK(nvga_fbreg_level(&r, &ops, 3, 1).status == NVGA_FBREG_PIPE_NULL);
    CHECK(f.mode_changes == 1);
    f.pipes[1] = &pipe_objs[1];
    f.pipe_drives[1] = FB(0);
    CHECK(nvga_fbreg_level(&r, &ops, 3, 1).status == NVGA_FBREG_PIPE_OTHER_FB);
    CHECK(f.mode_changes == 1);
    f.pipe_drives[1] = FB(1);
    f.count = 1;
    CHECK(nvga_fbreg_level(&r, &ops, 3, 1).status == NVGA_FBREG_PIPE_OTHER_FB);
    CHECK(f.mode_changes == 1);
    f.count = 2;
    f.pipes_known = 0;
    CHECK(nvga_fbreg_level(&r, &ops, 3, 1).status == NVGA_FBREG_PIPE_UNKNOWN);
    CHECK(f.mode_changes == 1);
    f.pipes_known = 1;
    CHECK(nvga_fbreg_level(&r, &ops, 3, 1).did & NVGA_FBREG_DID_REDELIVER);
    CHECK(f.mode_changes == 2 && f.found_calls == 2);

    /* First broadcast failed validation, but a subsequent explicit level 3
     * may arm once the pre-existing family entry is sound. */
    fam_init(&f, &ops, &r);
    f.count = 1;
    nvga_fbreg_publish(&r, FB(0), 0);
    CHECK(nvga_fbreg_level(&r, &ops, 3, 1).status == NVGA_FBREG_PIPE_NULL);
    CHECK(!r.armed && r.piped == 1u && f.mode_changes == 0);
    f.pipes[0] = &pipe_objs[0];
    f.pipe_drives[0] = FB(6);
    CHECK(nvga_fbreg_level(&r, &ops, 3, 1).did & NVGA_FBREG_DID_ARM);
    CHECK(r.armed && f.mode_changes == 1 && f.found_calls == 1);
}

int main(void)
{
    test_broadcast_revalidation();
    test_publish();
    test_one_monitor();
    test_second_monitor();
    test_stop_at_empty();
    test_count_unknown();
    test_null_pipe_rollback();
    test_null_pipe_refused();
    test_walk_stops();
    test_level2();
    test_levels();
    printf("nvga_fam_fbreg: %d/%d checks passed\n", checks - failures, checks);
    return failures != 0;
}
