/* NVGDisplay D-D14: the console client (nvgd_console.c), started and stopped with the module.
 * SPDX-License-Identifier: GPL-3.0-only */
#ifndef NVGD_CONSOLE_H
#define NVGD_CONSOLE_H
int  nvgd_console_init(void);
void nvgd_console_fini(void);
#if defined(NVGD_HOST_TEST)
struct NvKmsKapiFunctionsTable;
void nvgd_console_test_set_kapi(const struct NvKmsKapiFunctionsTable *t);
void nvgd_console_test_flush(void);
#endif
#endif
