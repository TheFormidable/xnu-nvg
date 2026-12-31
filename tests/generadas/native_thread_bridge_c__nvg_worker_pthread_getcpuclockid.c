// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_worker_pthread_getcpuclockid (native/thread_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/thread_bridge.c"

int main(void){
    int32_t c=55;
    assert(nvg_worker_pthread_getcpuclockid(0,&c)==3);assert(nvg_worker_pthread_getcpuclockid(1,0)==22);
    errno=77;assert(nvg_worker_pthread_getcpuclockid(1,&c)==95&&c==55&&errno==77);
    return 0;
}
