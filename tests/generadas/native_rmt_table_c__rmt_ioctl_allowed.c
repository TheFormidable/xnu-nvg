// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de rmt_ioctl_allowed (native/rmt_table.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/rmt_table.c"

int main(void){
    for(size_t i=0;i<rmt_ioctl_count;i++)if(!(rmt_ioctls[i].kind&RMT_IOCTL_VARIABLE))assert(rmt_ioctl_allowed(rmt_ioctls[i].request)==1);
    assert(!rmt_ioctl_allowed(0));assert(!rmt_ioctl_allowed(0xc0114629));
    uint64_t c=0xc00046c8u;
    assert(!rmt_ioctl_allowed(c));assert(rmt_ioctl_allowed(c+(72u<<16))==1);assert(rmt_ioctl_allowed(c+((72u*128)<<16))==1);
    assert(!rmt_ioctl_allowed(c+((72u*129)<<16)));assert(!rmt_ioctl_allowed(c+(73u<<16)));assert(!rmt_ioctl_allowed(c+(36u<<16)));
    return 0;
}
