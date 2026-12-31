// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de rmt_ioctl_find (native/rmt_table.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/rmt_table.c"

int main(void){
    for(size_t i=0;i<rmt_ioctl_count;i++)assert(rmt_ioctl_find(rmt_ioctls[i].request)==&rmt_ioctls[i]);
    assert(!rmt_ioctl_find(0));assert(!rmt_ioctl_find(0xc0114629));assert(!rmt_ioctl_find(0xc0104628));
    const struct rmt_ioctl *c=rmt_ioctl_find(0xc00046c8u+(72u<<16));assert(c&&c->escape==0xc8);
    assert(rmt_ioctl_find(0xfff0000u+0xc00046c8u)==c);assert(rmt_ioctl_find(0xc00046c8u)==c);
    assert(!rmt_ioctl_find(0x800046c8u));assert(!rmt_ioctl_find(0xc00046c9u+0x10000));
    return 0;
}
