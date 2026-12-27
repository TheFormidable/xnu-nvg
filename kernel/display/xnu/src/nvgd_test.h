/* NVGDisplay host harness hooks (NVGD_HOST_TEST builds only; never in the kext). SPDX-License-Identifier: GPL-3.0-only */
#ifndef NVGD_TEST_H
#define NVGD_TEST_H
#include "kernel-open/common/inc/nv-modeset-interface.h"
void nvgd_os_set_rm_ops_source(NV_STATUS (*get)(nvidia_modeset_rm_ops_t *));
int  nvgd_test_runtime_start(void);
void nvgd_test_runtime_stop(void);
void nvgd_test_lock(void);
void nvgd_test_unlock(void);
int  nvgd_test_lock_held(void);
int  nvgd_test_on_worker(void);
void nvgd_test_flush(void);
int  nvgd_test_pm_trylock(void);
void nvgd_test_pm_unlock(void);
void nvgd_test_pm_write_lock(void);
void nvgd_test_pm_write_unlock(void);
#endif
