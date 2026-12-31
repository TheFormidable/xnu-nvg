// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de err (native/thread_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/thread_bridge.c"

int main(void){
    int in[]={0,EINVAL,EAGAIN,ENOMEM,ESRCH,EDEADLK,EPERM,EBUSY,ERANGE,ENOTSUP,EIO,ETIMEDOUT};
    int out[]={0,22,11,12,3,35,1,16,34,95,95,95};
    for(int i=0;i<12;i++)assert(err(in[i])==out[i]);
    return 0;
}
