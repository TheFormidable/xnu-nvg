// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_pthread_attr_destroy (native/thread_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/thread_bridge.c"

int main(void){
    uint64_t a[7],z[7]={0};
    assert(nvg_pthread_attr_destroy(0)==22);
    nvg_pthread_attr_init(a);a[4]=1;assert(nvg_pthread_attr_destroy(a)==95&&a[0]==ATTR_MAGIC);
    a[4]=0;assert(nvg_pthread_attr_destroy(a)==0&&!memcmp(a,z,56));
    assert(nvg_pthread_attr_destroy(a)==22);
    return 0;
}
