/* SPDX-License-Identifier: GPL-3.0-only
 * Provenance: NVGA A8 (2508c38b:docs/historico/diseno/NVGA-A8-sala-limpia.md), written from the clean-room specification only.
 *
 * Host test of kext/nvga_fam_rmc.c, RM clients opened through the accelerator (spec 02): which types are RMT ones; the
 * order of spec 02 §2 with the result and the unwinding of every failure, read from a log of the calls; the client
 * made for the opening task only; the carriers' round robin (all 32, fewer after a failed creation, none); the close
 * that waits for the opens in flight, with real threads; and spec 02's acceptance 3 as a count (50 000 opens and
 * closes, 30 000 open at once, no carrier above 1019 children). IOKit and NVGRM are doubles that exist only here.
 * Exit 0 when every check passed.
 */
#define _DEFAULT_SOURCE   /* usleep */
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "nvga_fam_rmc.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ---- the doubles: one log of every call, to check orders ---- */
static char LOG[2048];
static void say(const char *s) { if (strlen(LOG) + strlen(s) + 2 < sizeof LOG) { strcat(LOG, s); strcat(LOG, " "); } }

#define TASK_A ((void *) 0x7a)
#define SEC_A ((void *) 0x5ec)
#define RM_SVC ((void *) 0x4d)

struct client { int live, attached, started; void *carrier; void *task, *sec; uint32_t kind; };
static struct client CL[64];
static int ncl;

static struct {
    pthread_mutex_t mu;
    pthread_cond_t cv;
    int locked, wakes;
    int no_rm, rm_holds;
    uint32_t rm_status;        /* what new_client answers */
    int rm_gives_anyway;       /* on an error, still hands out an object */
    int rm_empty;              /* success without an object */
    int attach_fails, start_fails;
    void *seen_task, *seen_sec;
    uint32_t seen_kind;
    volatile int gate;         /* new_client waits while 1 (the close test) */
    volatile int in_rm;
} D = { .mu = PTHREAD_MUTEX_INITIALIZER, .cv = PTHREAD_COND_INITIALIZER };

static void d_lock(void *c) { (void) c; pthread_mutex_lock(&D.mu); D.locked = 1; }
static void d_unlock(void *c) { (void) c; D.locked = 0; pthread_mutex_unlock(&D.mu); }
static void d_wake(void *c) { (void) c; CHECK(D.locked); D.wakes++; pthread_cond_broadcast(&D.cv); say("wake"); }
static void *d_find_rm(void *c) { (void) c; CHECK(!D.locked); say("find_rm"); if (D.no_rm) return NULL; D.rm_holds++; return RM_SVC; }
static void d_put_rm(void *c, void *rm) { (void) c; CHECK(rm == RM_SVC); D.rm_holds--; say("put_rm"); }
static uint32_t d_new_client(void *c, void *rm, void *task, void *sec, uint32_t kind, void **uc)
{
    (void) c;
    CHECK(!D.locked && rm == RM_SVC);
    __atomic_store_n(&D.in_rm, 1, __ATOMIC_RELEASE);
    while (__atomic_load_n(&D.gate, __ATOMIC_ACQUIRE))
        usleep(100);
    say("new_client");
    D.seen_task = task;
    D.seen_sec = sec;
    D.seen_kind = kind;
    *uc = NULL;
    if ((D.rm_status && !D.rm_gives_anyway) || D.rm_empty)
        return D.rm_status;
    struct client *k = &CL[ncl++ % 64];
    memset(k, 0, sizeof *k);
    k->live = 1;
    k->task = task;
    k->sec = sec;
    k->kind = kind;
    *uc = k;
    return D.rm_status;
}
static int d_attach(void *c, void *uc, void *carrier) { (void) c; CHECK(!D.locked); say("attach"); if (D.attach_fails) return 0; ((struct client *) uc)->attached = 1; ((struct client *) uc)->carrier = carrier; return 1; }
static int d_start(void *c, void *uc, void *carrier) { (void) c; CHECK(((struct client *) uc)->carrier == carrier); say("start"); if (D.start_fails) return 0; ((struct client *) uc)->started = 1; return 1; }
static void d_detach(void *c, void *uc, void *carrier) { (void) c; CHECK(((struct client *) uc)->carrier == carrier); say("detach"); ((struct client *) uc)->attached = 0; }
static void d_release(void *c, void *uc) { (void) c; say("release"); ((struct client *) uc)->live = 0; }

static const struct nvga_rmc_ops OPS = { NULL, d_lock, d_unlock, d_wake, d_find_rm, d_put_rm, d_new_client,
                                         d_attach, d_start, d_detach, d_release };

static int CAR[NVGA_RMC_CARRIERS];   /* the carriers' identities */

static void fresh(struct nvga_rmc *s, uint32_t carriers)
{
    nvga_rmc_init(s);
    for (uint32_t i = 0; i < carriers; i++)
        CHECK(nvga_rmc_add_carrier(s, &CAR[i]));
    D.no_rm = D.rm_gives_anyway = D.rm_empty = D.attach_fails = D.start_fails = 0;
    D.rm_status = NVGA_IOR_SUCCESS;
    LOG[0] = 0;
}

/* ---- tests ---- */

static void test_route(void)
{
    uint32_t k = 99;
    CHECK(nvga_rmc_route(0, &k) == NVGA_RMC_FAMILY && k == 99);
    CHECK(nvga_rmc_route(4, &k) == NVGA_RMC_FAMILY);                     /* a family type */
    CHECK(nvga_rmc_route(0x4e560000u, &k) == NVGA_RMC_FAMILY);           /* the reference driver's prefix is not NVGA's */
    CHECK(nvga_rmc_route(0x4e460100u, &k) == NVGA_RMC_FAMILY);
    CHECK(nvga_rmc_route(NVGA_UC_CONTROL, &k) == NVGA_RMC_NVGA && k == 99);
    CHECK(nvga_rmc_route(NVGA_UC_TYPE_BASE, &k) == NVGA_RMC_NVGA);
    CHECK(nvga_rmc_route(0x4e4700ffu, &k) == NVGA_RMC_NVGA);
    CHECK(nvga_rmc_route(0x4e470200u, &k) == NVGA_RMC_NVGA);
    CHECK(nvga_rmc_route(0x4e47ffffu, &k) == NVGA_RMC_NVGA);
    CHECK(nvga_rmc_route(NVGA_UC_RMT_CTL, &k) == NVGA_RMC_RMT && k == 0);
    CHECK(nvga_rmc_route(NVGA_UC_RMT_GPU, &k) == NVGA_RMC_RMT && k == 1);
    CHECK(nvga_rmc_route(0x4e4701ffu, &k) == NVGA_RMC_RMT && k == 0xff);
    CHECK(nvga_rmc_route(NVGA_UC_RMT_GPU, NULL) == NVGA_RMC_RMT);
}

static void test_open_order(void)
{
    struct nvga_rmc s;
    void *h = (void *) 1;

    /* success: steps 1 to 6, the RM held only around step 2, the client made for the opener */
    fresh(&s, 3);
    CHECK(nvga_rmc_open(&s, &OPS, TASK_A, SEC_A, NVGA_UC_RMT_GPU, &h) == NVGA_IOR_SUCCESS);
    CHECK(strcmp(LOG, "find_rm new_client put_rm attach start ") == 0);
    struct client *k = h;
    CHECK(k && k->live && k->attached && k->started && k->carrier == &CAR[0]);
    CHECK(k->task == TASK_A && k->sec == SEC_A && k->kind == 1);
    CHECK(D.rm_holds == 0 && s.inflight == 0 && s.st.opens == 1 && s.st.opened == 1);
    LOG[0] = 0;
    CHECK(nvga_rmc_open(&s, &OPS, TASK_A, NULL, NVGA_UC_RMT_CTL, &h) == NVGA_IOR_SUCCESS);
    CHECK(((struct client *) h)->kind == 0 && ((struct client *) h)->carrier == &CAR[1]);

    /* arguments: nothing is called */
    fresh(&s, 3);
    CHECK(nvga_rmc_open(&s, &OPS, TASK_A, SEC_A, NVGA_UC_CONTROL, &h) == NVGA_IOR_BAD_ARGUMENT && h == NULL);
    CHECK(nvga_rmc_open(&s, &OPS, TASK_A, SEC_A, 4, &h) == NVGA_IOR_BAD_ARGUMENT);
    CHECK(nvga_rmc_open(&s, &OPS, NULL, SEC_A, NVGA_UC_RMT_GPU, &h) == NVGA_IOR_BAD_ARGUMENT);
    CHECK(nvga_rmc_open(&s, &OPS, TASK_A, SEC_A, NVGA_UC_RMT_GPU, NULL) == NVGA_IOR_BAD_ARGUMENT);
    CHECK(LOG[0] == 0 && s.st.refused_args == 4 && s.inflight == 0 && s.next == 0);

    /* 1. no RM: NotAttached (spec 02, acceptance 4) */
    fresh(&s, 3);
    D.no_rm = 1;
    h = (void *) 1;
    CHECK(nvga_rmc_open(&s, &OPS, TASK_A, SEC_A, NVGA_UC_RMT_GPU, &h) == NVGA_IOR_NOT_ATTACHED && h == NULL);
    CHECK(strcmp(LOG, "find_rm ") == 0 && s.st.no_rm == 1 && s.next == 0);

    /* 2. the RM's own code, unchanged (an RM kind it does not know: acceptance 4) */
    fresh(&s, 3);
    D.rm_status = NVGA_IOR_BAD_ARGUMENT;
    CHECK(nvga_rmc_open(&s, &OPS, TASK_A, SEC_A, 0x4e470107u, &h) == NVGA_IOR_BAD_ARGUMENT && h == NULL);
    CHECK(D.seen_kind == 7 && strcmp(LOG, "find_rm new_client put_rm ") == 0);
    CHECK(s.st.rm_refused == 1 && s.st.last_rm_status == NVGA_IOR_BAD_ARGUMENT && D.rm_holds == 0);
    fresh(&s, 3);
    D.rm_status = NVGA_IOR_UNSUPPORTED;   /* an NVGRM without the call (docs §3.3) */
    CHECK(nvga_rmc_open(&s, &OPS, TASK_A, SEC_A, NVGA_UC_RMT_CTL, &h) == NVGA_IOR_UNSUPPORTED);
    fresh(&s, 3);
    D.rm_status = NVGA_IOR_NO_MEMORY;
    D.rm_gives_anyway = 1;                /* an error with an object: the object is let go */
    CHECK(nvga_rmc_open(&s, &OPS, TASK_A, SEC_A, NVGA_UC_RMT_CTL, &h) == NVGA_IOR_NO_MEMORY && h == NULL);
    CHECK(strcmp(LOG, "find_rm new_client put_rm release ") == 0);
    /* success without an object: NoResources */
    fresh(&s, 3);
    D.rm_empty = 1;
    CHECK(nvga_rmc_open(&s, &OPS, TASK_A, SEC_A, NVGA_UC_RMT_CTL, &h) == NVGA_IOR_NO_RESOURCES && h == NULL);
    CHECK(strcmp(LOG, "find_rm new_client put_rm ") == 0 && s.st.rm_empty == 1);

    /* 3. no carrier: the client is let go, NoResources, and the turn still moves on */
    fresh(&s, 0);
    CHECK(nvga_rmc_open(&s, &OPS, TASK_A, SEC_A, NVGA_UC_RMT_GPU, &h) == NVGA_IOR_NO_RESOURCES && h == NULL);
    CHECK(strcmp(LOG, "find_rm new_client put_rm release ") == 0 && s.st.no_carrier == 1 && s.next == 1);
    CHECK(!CL[(ncl - 1) % 64].live);

    /* 4. attach fails: release, InternalError */
    fresh(&s, 2);
    D.attach_fails = 1;
    CHECK(nvga_rmc_open(&s, &OPS, TASK_A, SEC_A, NVGA_UC_RMT_GPU, &h) == NVGA_IOR_INTERNAL_ERROR && h == NULL);
    CHECK(strcmp(LOG, "find_rm new_client put_rm attach release ") == 0 && s.st.attach_failed == 1);

    /* 5. start fails: detach, release, InternalError */
    fresh(&s, 2);
    D.start_fails = 1;
    CHECK(nvga_rmc_open(&s, &OPS, TASK_A, SEC_A, NVGA_UC_RMT_GPU, &h) == NVGA_IOR_INTERNAL_ERROR && h == NULL);
    CHECK(strcmp(LOG, "find_rm new_client put_rm attach start detach release ") == 0 && s.st.start_failed == 1);
    k = &CL[(ncl - 1) % 64];
    CHECK(!k->live && !k->attached);
    CHECK(s.inflight == 0 && D.wakes == 0);
}

static void test_carriers(void)
{
    struct nvga_rmc s;
    void *h;
    /* all 32, in turn, and round again */
    fresh(&s, NVGA_RMC_CARRIERS);
    CHECK(s.count == NVGA_RMC_CARRIERS && !nvga_rmc_add_carrier(&s, &CAR[0]));   /* full */
    int order = 1;
    for (uint32_t i = 0; i < 3 * NVGA_RMC_CARRIERS; i++) {
        CHECK(nvga_rmc_open(&s, &OPS, TASK_A, SEC_A, NVGA_UC_RMT_GPU, &h) == NVGA_IOR_SUCCESS);
        if (((struct client *) h)->carrier != &CAR[i % NVGA_RMC_CARRIERS])
            order = 0;
    }
    CHECK(order);
    /* the creation stopped at the 4th: the 3 made serve, in turn */
    nvga_rmc_init(&s);
    CHECK(nvga_rmc_add_carrier(&s, &CAR[0]) && nvga_rmc_add_carrier(&s, &CAR[1]) && nvga_rmc_add_carrier(&s, &CAR[2]));
    nvga_rmc_seal(&s);
    CHECK(!nvga_rmc_add_carrier(&s, &CAR[3]) && s.count == 3);
    CHECK(!nvga_rmc_add_carrier(&s, NULL));
    CHECK(nvga_rmc_pick(&s) == &CAR[0] && nvga_rmc_pick(&s) == &CAR[1] && nvga_rmc_pick(&s) == &CAR[2] &&
          nvga_rmc_pick(&s) == &CAR[0]);
    /* a failed open still moves the turn: the next open gets the next carrier */
    fresh(&s, 3);
    D.attach_fails = 1;
    CHECK(nvga_rmc_open(&s, &OPS, TASK_A, SEC_A, NVGA_UC_RMT_GPU, &h) == NVGA_IOR_INTERNAL_ERROR);
    D.attach_fails = 0;
    CHECK(nvga_rmc_open(&s, &OPS, TASK_A, SEC_A, NVGA_UC_RMT_GPU, &h) == NVGA_IOR_SUCCESS);
    CHECK(((struct client *) h)->carrier == &CAR[1]);
    /* no carrier: the turn moves on all the same */
    nvga_rmc_init(&s);
    CHECK(nvga_rmc_pick(&s) == NULL && nvga_rmc_pick(&s) == NULL && s.next == 2);
    /* the turn wraps at 2^32 without leaving the table */
    fresh(&s, 3);
    s.next = 0xffffffffu;
    CHECK(nvga_rmc_pick(&s) == &CAR[0xffffffffu % 3] && nvga_rmc_pick(&s) == &CAR[0]);
}

/* spec 02, acceptance 3, as counts: 50 000 opens and closes with up to 30 000 open at once never put more than
 * 1019 clients under one carrier */
static void test_capacity(void)
{
    static uint16_t under[NVGA_RMC_CARRIERS];
    static uint8_t which[30000];
    struct nvga_rmc s;
    nvga_rmc_init(&s);
    for (uint32_t i = 0; i < NVGA_RMC_CARRIERS; i++)
        nvga_rmc_add_carrier(&s, &CAR[i]);
    uint32_t open = 0, maxunder = 0;
    for (uint32_t n = 0; n < 50000; n++) {
        if (open == 30000) {   /* the oldest closes */
            for (uint32_t k = 0; k < 10000; k++)
                under[which[k]]--;
            memmove(which, which + 10000, 20000);
            open = 20000;
        }
        const uint32_t c = (uint32_t) ((int *) nvga_rmc_pick(&s) - CAR);
        which[open++] = (uint8_t) c;
        if (++under[c] > maxunder)
            maxunder = under[c];
    }
    CHECK(maxunder <= 1019);
    CHECK(maxunder == 30000 / NVGA_RMC_CARRIERS + 1);   /* 938: even within one */
}

/* ---- the close, with threads ---- */

static struct nvga_rmc TS;
static uint32_t TR;
static void *opener(void *arg)
{
    void *h = NULL;
    (void) arg;
    TR = nvga_rmc_open(&TS, &OPS, TASK_A, SEC_A, NVGA_UC_RMT_GPU, &h);
    return NULL;
}

static void test_close(void)
{
    /* nothing in flight: close drains at once, take hands over every carrier and empties the table */
    struct nvga_rmc s;
    void *out[NVGA_RMC_CARRIERS];
    fresh(&s, 5);
    CHECK(nvga_rmc_take(&s, out) == 0 && s.count == 5);   /* not before the close */
    CHECK(nvga_rmc_close(&s) == 1 && nvga_rmc_drained(&s));
    CHECK(nvga_rmc_take(&s, out) == 5 && out[0] == &CAR[0] && out[4] == &CAR[4] && s.count == 0);
    CHECK(nvga_rmc_take(&s, out) == 0);
    CHECK(!nvga_rmc_add_carrier(&s, &CAR[0]));
    void *h = (void *) 1;
    LOG[0] = 0;
    CHECK(nvga_rmc_open(&s, &OPS, TASK_A, SEC_A, NVGA_UC_RMT_GPU, &h) == NVGA_IOR_NOT_ATTACHED && h == NULL);
    CHECK(LOG[0] == 0 && s.st.refused_closing == 1);

    /* an open in flight (inside the RM): the close waits for it, the open's carrier is still in the table */
    fresh(&TS, 2);
    D.wakes = 0;
    __atomic_store_n(&D.in_rm, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&D.gate, 1, __ATOMIC_RELEASE);
    pthread_t t;
    pthread_create(&t, NULL, opener, NULL);
    while (!__atomic_load_n(&D.in_rm, __ATOMIC_ACQUIRE))
        usleep(100);
    pthread_mutex_lock(&D.mu);
    int drained = nvga_rmc_close(&TS);
    CHECK(!drained && TS.inflight == 1);
    __atomic_store_n(&D.gate, 0, __ATOMIC_RELEASE);
    while (!nvga_rmc_drained(&TS))
        pthread_cond_wait(&D.cv, &D.mu);
    CHECK(nvga_rmc_take(&TS, out) == 2);
    pthread_mutex_unlock(&D.mu);
    pthread_join(t, NULL);
    CHECK(TR == NVGA_IOR_SUCCESS && D.wakes == 1);   /* it had entered: it finishes, and wakes the closer once */
}

int main(void)
{
    test_route();
    test_open_order();
    test_carriers();
    test_capacity();
    test_close();
    printf("test_nvga_fam_rmc: %d/%d\n", checks - failures, checks);
    return failures != 0;
}
