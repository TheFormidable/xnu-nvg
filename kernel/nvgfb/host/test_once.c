/* Host test of nvgfb_once.h (C-144): one thread call of a kind scheduled or running at a time, and the last request
 * always served by a run that starts after it. The "thread call" here is a worker thread fed by a counter, the way
 * thread_call_enter would schedule it; no IOKit or GPU is involved. */
#include <pthread.h>
#include <stdio.h>
#include "nvgfb_once.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static volatile uint32_t S;
static volatile int scheduled, max_scheduled, stop;
static volatile unsigned version, served, runs;

static void schedule(void)
{
    const int n = __atomic_add_fetch(&scheduled, 1, __ATOMIC_SEQ_CST);
    int m = __atomic_load_n(&max_scheduled, __ATOMIC_SEQ_CST);
    while (n > m && !__atomic_compare_exchange_n(&max_scheduled, &m, n, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) { }
}

static void *worker(void *u)
{
    (void)u;
    for (;;) {
        /* stop is read first: it is set after the producers end, so seeing it means "scheduled" below is final */
        const int stopping = __atomic_load_n(&stop, __ATOMIC_SEQ_CST);
        if (__atomic_load_n(&scheduled, __ATOMIC_SEQ_CST) == 0) {
            if (stopping) return 0;
            continue;
        }
        nvgfb_once_begin(&S);
        __atomic_store_n(&served, __atomic_load_n(&version, __ATOMIC_SEQ_CST), __ATOMIC_SEQ_CST);   /* reads the latest */
        __atomic_add_fetch(&runs, 1, __ATOMIC_SEQ_CST);
        const int again = nvgfb_once_end(&S);
        if (again) schedule();          /* rescheduled before this run is over */
        __atomic_sub_fetch(&scheduled, 1, __ATOMIC_SEQ_CST);
    }
}

static void *producer(void *u)
{
    (void)u;
    for (int i = 0; i < 200000; i++) {
        __atomic_add_fetch(&version, 1, __ATOMIC_SEQ_CST);
        if (nvgfb_once_arm(&S)) schedule();
    }
    return 0;
}

int main(void)
{
    /* sequential */
    S = NVGFB_ONCE_IDLE;
    CHECK(nvgfb_once_arm(&S) == 1);                 /* idle: schedule */
    CHECK(nvgfb_once_arm(&S) == 0);                 /* scheduled, not running: nothing more */
    nvgfb_once_begin(&S);                           /* runs: the request above is served by this run */
    CHECK(nvgfb_once_end(&S) == 0 && S == NVGFB_ONCE_IDLE);
    CHECK(nvgfb_once_arm(&S) == 1);
    nvgfb_once_begin(&S);
    CHECK(nvgfb_once_arm(&S) == 0);                 /* while it runs */
    CHECK(nvgfb_once_arm(&S) == 0);                 /* many requests, one mark */
    CHECK(nvgfb_once_end(&S) == 1 && S == NVGFB_ONCE_BUSY);   /* scheduled again, still busy */
    CHECK(nvgfb_once_arm(&S) == 0);                 /* no second schedule while the rerun is pending */
    nvgfb_once_begin(&S);
    CHECK(nvgfb_once_end(&S) == 0 && S == NVGFB_ONCE_IDLE);

    /* concurrent: 4 producers at full speed, one worker */
    S = NVGFB_ONCE_IDLE;
    pthread_t w, p[4];
    pthread_create(&w, 0, worker, 0);
    for (int i = 0; i < 4; i++) pthread_create(&p[i], 0, producer, 0);
    for (int i = 0; i < 4; i++) pthread_join(p[i], 0);
    __atomic_store_n(&stop, 1, __ATOMIC_SEQ_CST);
    pthread_join(w, 0);
    /* a rerun is counted before its run ends, so 2 at the instant of the hand-over, never more */
    CHECK(max_scheduled <= 2);
    CHECK(served == version);                       /* the last request was served */
    CHECK(S == NVGFB_ONCE_IDLE);
    CHECK(runs < version);                          /* requests were coalesced */
    printf("test_once: %d/%d (runs %u for %u requests)\n", checks - fails, checks, runs, version);
    return fails != 0;
}
