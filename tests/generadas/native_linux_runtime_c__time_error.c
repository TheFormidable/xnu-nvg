// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de time_error (native/linux_runtime.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/linux_runtime.c"

int main(void){
    int in[]={EINVAL,EFAULT,EPERM,EOVERFLOW,EIO,0,ENOMEM},out[]={22,14,1,75,5,5,5};
    for(int i=0;i<7;i++){*nvg_errno_location()=-9;assert(time_error(in[i])==-1&&*nvg_errno_location()==out[i]);}
    return 0;}
