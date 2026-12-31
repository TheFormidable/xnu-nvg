// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_link_name_address (native/link_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/link_bridge.c"

static struct nvg_phdr ph[3]={{.type=1,.vaddr=0x2345,.memsz=0x1000},{.type=1,.vaddr=0x5000,.memsz=0x100},{.type=1,.vaddr=0x100,.memsz=0}};
static void mod(unsigned i,const char*n,uintptr_t base){strcpy(modules[i].name,n);modules[i].base=base;modules[i].span=0x10000;modules[i].phdr=ph;modules[i].phnum=3;}
static void sym(unsigned id,const char*n,uintptr_t a,size_t sz){struct symbol*s=&symbols[count++];s->id=id;strcpy(s->name,n);s->address=a;s->size=sz;}
#include <assert.h>
int main(void){char n[16];uintptr_t off=99;mod(1,"liba",0x1000);mod(MODULES,"longername",0x100000);
 assert(nvg_link_name_address(0x1000,NULL,16,&off)==0);assert(nvg_link_name_address(0x1000,n,0,&off)==0);assert(nvg_link_name_address(0x1000,n,16,NULL)==0);
 assert(nvg_link_name_address(0x1000,n,16,&off)==1&&!strcmp(n,"liba")&&off==0);
 assert(nvg_link_name_address(0x10fff,n,16,&off)==1&&off==0xffff);
 assert(nvg_link_name_address(0x11000,n,16,&off)==0&&off==0xffff);assert(nvg_link_name_address(0xfff,n,16,&off)==0);
 assert(nvg_link_name_address(0x100005,n,5,&off)==1&&!strcmp(n,"long")&&off==5);
 modules[1].phdr=NULL;assert(nvg_link_name_address(0x1000,n,16,&off)==0);modules[1].phdr=ph;
 pthread_mutex_lock(&lock);off=3;assert(nvg_link_name_address(0x1000,n,16,&off)==0&&off==3);pthread_mutex_unlock(&lock);
 assert(nvg_link_name_address(0x1000,n,16,&off)==1);assert(pthread_mutex_trylock(&lock)==0);return 0;}
