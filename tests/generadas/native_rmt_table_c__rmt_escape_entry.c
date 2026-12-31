// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de rmt_escape_entry (native/rmt_table.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/rmt_table.c"

int main(void){
    for(size_t i=0;i<rmt_ioctl_count;i++){const struct rmt_ioctl *e=&rmt_ioctls[i];
        const struct rmt_ioctl *r=rmt_escape_entry(e->escape,e->size);assert(r&&r->escape==e->escape&&r->size==e->size);
        if(!(e->kind&RMT_IOCTL_VARIABLE)){assert(!rmt_escape_entry(e->escape,e->size+1));assert(!rmt_escape_entry(e->escape,0));}}
    assert(rmt_escape_entry(0x2b,32)->size==32);assert(rmt_escape_entry(0x2b,48)->size==48);
    assert(!rmt_escape_entry(0,16));
    assert(!rmt_escape_entry(0xc8,0));assert(!rmt_escape_entry(0xc8,73));assert(rmt_escape_entry(0xc8,144));
    assert(rmt_escape_entry(0xc8,72*128));assert(!rmt_escape_entry(0xc8,72*129));
    return 0;
}
