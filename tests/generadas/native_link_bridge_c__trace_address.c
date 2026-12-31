// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de trace_address (native/link_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/link_bridge.c"

#include <assert.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
static char out[4096];static int p_[2]={-1,-1};
static void cap_init(void){assert(!pipe(p_));dup2(p_[1],2);fcntl(p_[0],F_SETFL,O_NONBLOCK);}
static int got(void){ssize_t n=read(p_[0],out,sizeof out-1);if(n<0)n=0;out[n]=0;return (int)n;}
static struct nvg_phdr ph[3]={{.type=1,.vaddr=0x2345,.memsz=0x1000},{.type=1,.vaddr=0x5000,.memsz=0x100},{.type=1,.vaddr=0x100,.memsz=0}};
static void mod(unsigned i,const char*n,uintptr_t base){strcpy(modules[i].name,n);modules[i].base=base;modules[i].span=0x10000;modules[i].phdr=ph;modules[i].phnum=3;}
static void sym(unsigned id,const char*n,uintptr_t a,size_t sz){struct symbol*s=&symbols[count++];s->id=id;strcpy(s->name,n);s->address=a;s->size=sz;}
int main(void){cap_init();mod(1,"liba",0x100000);mod(2,"libb",0x200000);mod(MODULES,"last",0x900000);
 sym(2,"v",0x102400,1);strcpy(symbols[0].version,"V1");sym(2,"f",0x102400,1);sym(1,"f2",0x102400,1);
 trace_address((void*)0x102400,1,1,(void*)0x202346);assert(got()==0);
 atomic_store(&trace_budget,10);errno=44;trace_address((void*)0x102400,2,1,(void*)0x202346);assert(errno==44&&got()>0);
 assert(strstr(out,"flag=2 ok=1 known_provider= known_symbol= owner= offset=0x0 caller_module= caller_offset=0x0\n"));
 assert(atomic_load(&trace_budget)==9);
 frozen=1;trace_address((void*)0x102400,1,0,(void*)0x202346);got();
 assert(strstr(out,"NVG_LINK_ADDRESS ptr=0x102400 flag=1 ok=0 known_provider=libb known_symbol=f owner=liba offset=0x2400 caller_module=libb caller_offset=0x2346\n"));
 modules[1].deferred=D_PENDING;trace_address((void*)0x102400,0,0,(void*)0x902346);got();
 assert(strstr(out,"owner= offset=0x0 caller_module=last caller_offset=0x2346"));
 trace_address((void*)0x902350,0,0,(void*)0x5);got();assert(strstr(out,"known_provider= known_symbol= owner=last offset=0x2350 caller_module= "));
 atomic_store(&trace_budget,0);trace_address((void*)1,0,0,(void*)1);assert(got()==0);return 0;}
