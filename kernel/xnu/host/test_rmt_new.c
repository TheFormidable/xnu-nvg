/* SPDX-License-Identifier: GPL-3.0-only
 * Host test of src/nvxnu_rmt_new.c: every row of the order in include/nvxnu_rmt_new.h, and that the probe NVGA's start
 * sends (every parameter NULL) is BAD_ARGUMENT in every service state. Exit 0 when every check passed.
 */
#include <stdio.h>
#include "nvxnu_rmt_new.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

int main(void)
{
    int out_slot, task_slot;
    const void *out = &out_slot, *task = &task_slot;

    /* the probe: answered as BAD_ARGUMENT whatever the state */
    for (int stopping = 0; stopping <= 1; stopping++)
        for (int dev = 0; dev <= 1; dev++)
            for (unsigned long kind = 0; kind <= 3; kind++) {
                CHECK(nvxnu_rmt_new_decide(0, 0, 0, stopping, dev) == NVXNU_RMT_NEW_BAD_ARGUMENT);
                CHECK(nvxnu_rmt_new_decide(0, task, kind, stopping, dev) == NVXNU_RMT_NEW_BAD_ARGUMENT);
            }
    /* no task, unknown kinds: BAD_ARGUMENT before any state */
    CHECK(nvxnu_rmt_new_decide(out, 0, 0, 0, 1) == NVXNU_RMT_NEW_BAD_ARGUMENT);
    CHECK(nvxnu_rmt_new_decide(out, 0, 1, 1, 0) == NVXNU_RMT_NEW_BAD_ARGUMENT);
    for (unsigned long kind = 3; kind < 300; kind++) {
        CHECK(nvxnu_rmt_new_decide(out, task, kind, 0, 1) == NVXNU_RMT_NEW_BAD_ARGUMENT);
        CHECK(nvxnu_rmt_new_decide(out, task, kind, 1, 0) == NVXNU_RMT_NEW_BAD_ARGUMENT);
    }
    CHECK(nvxnu_rmt_new_decide(out, task, ~0ul, 0, 1) == NVXNU_RMT_NEW_BAD_ARGUMENT);
    /* stopping: NOT_READY for every kind */
    CHECK(nvxnu_rmt_new_decide(out, task, 0, 1, 1) == NVXNU_RMT_NEW_NOT_READY);
    CHECK(nvxnu_rmt_new_decide(out, task, 1, 1, 1) == NVXNU_RMT_NEW_NOT_READY);
    CHECK(nvxnu_rmt_new_decide(out, task, 2, 1, 1) == NVXNU_RMT_NEW_NOT_READY);
    /* a device client needs the probed device; a control client does not (as the direct open) */
    CHECK(nvxnu_rmt_new_decide(out, task, 1, 0, 0) == NVXNU_RMT_NEW_NOT_READY);
    CHECK(nvxnu_rmt_new_decide(out, task, 0, 0, 0) == NVXNU_RMT_NEW_CREATE);
    CHECK(nvxnu_rmt_new_decide(out, task, 0, 0, 1) == NVXNU_RMT_NEW_CREATE);
    CHECK(nvxnu_rmt_new_decide(out, task, 1, 0, 1) == NVXNU_RMT_NEW_CREATE);
    /* /dev/nvidia-uvm: a client of its own class, which needs a task like the others; whether UVM is there is its nub's to say */
    CHECK(nvxnu_rmt_new_decide(out, 0, 2, 0, 1) == NVXNU_RMT_NEW_BAD_ARGUMENT);
    CHECK(nvxnu_rmt_new_decide(out, task, 2, 0, 1) == NVXNU_RMT_NEW_CREATE_UVM);
    CHECK(nvxnu_rmt_new_decide(out, task, 2, 0, 0) == NVXNU_RMT_NEW_CREATE_UVM);

    printf("test_rmt_new: %d/%d\n", checks - failures, checks);
    return failures != 0;
}
