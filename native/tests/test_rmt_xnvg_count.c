/* SPDX-License-Identifier: GPL-3.0-only
 *
 * xnvg-v1 event count (native/rmt_xnvg.c, rmt_xnvg_count_wait), any host. The kernel side here is a stand-in with the
 * contract of XnuNvgRMT's selector 3 (nvxnu_file_wait_event): 0 when an event is pending, and that return lowers it;
 * 2 on timeout; 1 when interrupted. It drives the order vfd's poll uses (sample with timeout 0, sleep with the count
 * it saw, sample again) and checks that an event the kernel hands to a sleep is still reported by the next sample
 * (K1 boot 12: it was lost, and each such fence wait took the ICD's whole 10 ms poll timeout).
 * Output: RMT_XNVG_COUNT PASS checks=N failures=0. */
#include "../../include/rmt_abi.h"
#include <errno.h>
#include <stdio.h>

static int checks, failures;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* The kernel stand-in: one pending flag per connection; `post_in_sleep` raises it while a sleeping wait runs. */
static int pending[4], post_in_sleep, interrupt_next, bad_result, calls;
static uint64_t last_ns;

static int kwait(void *ctx, uintptr_t conn, uint64_t timeout_ns, uint64_t *result) {
    (void)ctx;
    calls++;
    last_ns = timeout_ns;
    if (bad_result) { *result = 3; return 0; }
    if (interrupt_next) { interrupt_next = 0; *result = 1; return 0; }
    if (!pending[conn % 4] && timeout_ns && post_in_sleep) { post_in_sleep = 0; pending[conn % 4] = 1; }
    if (pending[conn % 4]) { pending[conn % 4] = 0; *result = 0; return 0; }
    *result = 2;
    return 0;
}

int main(void) {
    uint32_t count = 0, seen = 0;
    int rc;

    /* registration: nothing pending, the count starts at 0 */
    rc = rmt_xnvg_count_wait(NULL, 1, 0, 0, &count, kwait);
    CHECK(rc == 0 && count == 0 && calls == 1 && last_ns == 0, "registration sample: rc %d count %u", rc, count);
    seen = count;

    /* an event already pending at the sample: reported, the count moves once */
    pending[1] = 1;
    rc = rmt_xnvg_count_wait(NULL, 1, seen, 0, &count, kwait);
    CHECK(rc == 0 && count == seen + 1, "pending event sample: rc %d count %u", rc, count);
    seen = count;

    /* vfd's order when the GPU finishes after the process went to sleep: sample (nothing), sleep (woken by the
     * event, which the kernel consumes), sample again. The second sample must report it without the kernel. */
    rc = rmt_xnvg_count_wait(NULL, 1, seen, 0, &count, kwait);
    CHECK(rc == 0 && count == seen, "empty sample: rc %d count %u", rc, count);
    post_in_sleep = 1;
    rc = rmt_xnvg_count_wait(NULL, 1, seen, 9975, &count, kwait);
    CHECK(rc == 0 && count == seen + 1 && last_ns == 9975000u, "woken sleep: rc %d count %u ns %llu", rc, count,
          (unsigned long long)last_ns);
    int before = calls;
    rc = rmt_xnvg_count_wait(NULL, 1, seen, 0, &count, kwait);
    CHECK(rc == 0 && count == seen + 1, "sample after the woken sleep lost the event: rc %d count %u", rc, count);
    CHECK(calls == before, "a count ahead of seen still asked the kernel");
    rc = rmt_xnvg_count_wait(NULL, 1, seen, 9975, &count, kwait);
    CHECK(rc == 0 && count == seen + 1 && calls == before, "a sleep with seen behind the count slept: rc %d", rc);
    seen = count;  /* vfd reports it and commits */

    /* nothing more: a sleep times out and leaves the count */
    rc = rmt_xnvg_count_wait(NULL, 1, seen, 9975, &count, kwait);
    CHECK(rc == 0 && count == seen && calls == before + 1, "timed-out sleep: rc %d count %u", rc, count);

    /* interrupted: EINTR, the count does not move */
    interrupt_next = 1;
    rc = rmt_xnvg_count_wait(NULL, 1, seen, 9975, &count, kwait);
    CHECK(rc == EINTR && count == seen, "interrupted sleep: rc %d count %u", rc, count);

    /* connections are counted apart */
    pending[2] = 1;
    uint32_t other = 0;
    rc = rmt_xnvg_count_wait(NULL, 2, 0, 0, &other, kwait);
    CHECK(rc == 0 && other == 1, "second connection: rc %d count %u", rc, other);
    rc = rmt_xnvg_count_wait(NULL, 1, seen, 0, &count, kwait);
    CHECK(rc == 0 && count == seen, "first connection moved with the second: count %u", count);

    /* close forgets: a new connection with the same id starts again at 0 */
    rmt_xnvg_count_forget(2);
    rc = rmt_xnvg_count_wait(NULL, 2, 0, 0, &other, kwait);
    CHECK(rc == 0 && other == 0, "forgotten connection kept its count: %u", other);

    /* the kernel's contract is 0, 1 or 2; anything else is an error and moves nothing */
    bad_result = 1;
    rc = rmt_xnvg_count_wait(NULL, 1, seen, 0, &count, kwait);
    CHECK(rc == EIO, "kernel result 3 accepted: rc %d", rc);
    bad_result = 0;
    CHECK(rmt_xnvg_count_wait(NULL, 0, 0, 0, &count, kwait) == EINVAL, "connection 0 accepted");
    CHECK(rmt_xnvg_count_wait(NULL, 1, 0, 0, NULL, kwait) == EINVAL, "no count accepted");
    CHECK(rmt_xnvg_count_wait(NULL, 1, 0, 0, &count, NULL) == EINVAL, "no kernel wait accepted");

    /* the table is bounded: past it a wait is refused, never answered without a count */
    rmt_xnvg_count_forget(1);
    rmt_xnvg_count_forget(2);
    int refused = 0;
    for (uintptr_t c = 100; c < 100 + 1025; c++)
        if (rmt_xnvg_count_wait(NULL, c, 0, 0, &count, kwait) == ENOMEM) refused++;
    CHECK(refused == 1, "1025 connections: %d refused (1 expected)", refused);
    for (uintptr_t c = 100; c < 100 + 1025; c++) rmt_xnvg_count_forget(c);
    CHECK(rmt_xnvg_count_wait(NULL, 1, 0, 0, &count, kwait) == 0, "table not freed by forget");

    printf("RMT_XNVG_COUNT %s checks=%d failures=%d\n", failures ? "FAIL" : "PASS", checks, failures);
    return failures ? 1 : 0;
}
