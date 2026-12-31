// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de address_info (native/link_bridge.c), escrita por Claude */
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
int main(void){struct nvg_dl_info o;void*ex=(void*)7;uintptr_t B=0x100000;
 mod(1,"liba",B);sym(1,"f",B+0x2400,0x10);sym(1,"g",B+0x2400+8,4);sym(1,"z",B+0x2500,0);sym(1,"hi",B+0x5000,0x100);
 sym(2,"other",B+0x2401,0x100);
 assert(address_info((void*)(B+0x2400),&o,NULL,0)==0);frozen=1;
 assert(address_info((void*)(B+0x2400),NULL,NULL,0)==0);assert(address_info((void*)(B+0x2400),&o,NULL,1)==0);
 assert(address_info((void*)(B+0x2400),&o,&ex,3)==0&&ex==(void*)7);assert(address_info((void*)(B+0x2400),&o,&ex,-1)==0);
 assert(address_info((void*)(B+0x100),&o,NULL,0)==0);
 assert(address_info((void*)(B+0x2401),&o,NULL,0)==1);assert(!strcmp(o.fname,"liba")&&o.fbase==(void*)(B+0x2000));
 assert(!strcmp(o.sname,"f")&&o.saddr==(void*)(B+0x2400));
 assert(address_info((void*)(B+0x2409),&o,NULL,0)&&!strcmp(o.sname,"g"));
 assert(address_info((void*)(B+0x240c),&o,NULL,0)&&!strcmp(o.sname,"f"));
 assert(address_info((void*)(B+0x2410),&o,NULL,0)&&o.sname==NULL&&o.saddr==NULL);
 assert(address_info((void*)(B+0x2500),&o,NULL,0)&&!strcmp(o.sname,"z"));
 assert(address_info((void*)(B+0x2501),&o,NULL,0)&&o.sname==NULL);
 assert(address_info((void*)(B+0x2345),&o,NULL,0)&&o.sname==NULL);
 assert(address_info((void*)(B+0x5001),&o,NULL,0)&&!strcmp(o.sname,"hi"));
 symbols[0].elf_record=0x1234;strcpy(modules[1].path,"/p/liba");
 assert(address_info((void*)(B+0x2401),&o,&ex,1)==1&&ex==(void*)0x1234&&!strcmp(o.fname,"/p/liba"));
 assert(address_info((void*)(B+0x2410),&o,&ex,1)==1&&ex==NULL);
 ex=(void*)7;memset(&o,0x11,sizeof o);struct nvg_dl_info before=o;
 assert(address_info((void*)(B+0x2401),&o,&ex,2)==0&&ex==(void*)7&&!memcmp(&o,&before,sizeof o));
 modules[1].map.dynamic=(void*)1;assert(address_info((void*)(B+0x2401),&o,&ex,2)==1&&ex==&modules[1].map);
 modules[1].deferred=D_PENDING;assert(address_info((void*)(B+0x2401),&o,NULL,0)==0);
 modules[1].deferred=D_PUBLISHED;assert(address_info((void*)(B+0x2401),&o,NULL,0)==1);
 mod(MODULES,"last",0x900000);assert(address_info((void*)0x902346,&o,NULL,0)==1&&!strcmp(o.fname,"last"));
 assert(pthread_mutex_trylock(&lock)==0);return 0;}
