// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de name_addr (native/linux_runtime.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/linux_runtime.c"

#include <mach/mach.h>
static size_t got_len;static uintptr_t got_a;static int answer;
static int fake(uintptr_t a,char*name,size_t len,uintptr_t*off){got_a=a;got_len=len;if(!answer)return 0;snprintf(name,len,"libx.so");*off=0x2a;return 1;}
static void patch(void){ /* salto a fake() encima del sustituto débil, solo en este proceso */
    unsigned char*f=(unsigned char*)nvg_link_name_address;void*t=(void*)fake;
    vm_address_t pg=(vm_address_t)f&~(vm_address_t)4095;
    assert(!vm_protect(mach_task_self(),pg,8192,0,VM_PROT_READ|VM_PROT_WRITE|VM_PROT_COPY));
    f[0]=0x48;f[1]=0xb8;memcpy(f+2,&t,8);f[10]=0xff;f[11]=0xe0;
    assert(!vm_protect(mach_task_self(),pg,8192,0,VM_PROT_READ|VM_PROT_EXECUTE));}
int main(void){
    char b[64];patch();
    strcpy(b,"x");name_addr(0,b,sizeof b);assert(!b[0]&&!got_len);
    nvg_guest_heap_range(0x1000,0x2000);
    name_addr(0x1000,b,sizeof b);assert(got_a==0x1000&&got_len==64&&!strcmp(b," (guest code +0)"));
    name_addr(0x1abc,b,sizeof b);assert(!strcmp(b," (guest code +0xabc)"));
    strcpy(b,"x");name_addr(0x2000,b,sizeof b);assert(!b[0]);
    strcpy(b,"x");name_addr(0xfff,b,sizeof b);assert(!b[0]);
    answer=1;name_addr(0x1abc,b,sizeof b);assert(!strcmp(b," (libx.so+0x2a)"));
    name_addr(0x9999999,b,8);assert(!strcmp(b," (libx."));
    return 0;}
