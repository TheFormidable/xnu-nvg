#include "link_bridge.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static _Alignas(4096) unsigned char mapping[8192],other[4096];
static unsigned visits;
static int visit(struct nvg_phdr_info *p,size_t n,void *arg){
    assert(n==32&&p->phnum==1&&p->phdr[0].type==1);
    assert(p->addr==(uintptr_t)(visits?other:mapping));
    struct nvg_dl_info d;
    assert(nvg_dladdr((void*)(p->addr+p->phdr[0].vaddr),&d));
    assert(!strcmp(d.fname,p->name));
    visits++;return arg?19:0;
}
int main(void){
    struct nvg_phdr p={.type=1,.flags=5,.vaddr=128,.filesz=256,.memsz=512,.align=4096};
    assert(!nvg_link_register(1,"a.so","a.so"));
    assert(!nvg_link_register(2,"b.so","b.so"));
    assert(nvg_link_image(1,(uintptr_t)mapping,256,&p,1)==22);
    assert(!nvg_link_image(1,(uintptr_t)mapping,sizeof(mapping),&p,1));
    assert(nvg_link_image(2,(uintptr_t)mapping,sizeof(mapping),&p,1)==17);
    assert(!nvg_link_image(2,(uintptr_t)other,sizeof(other),&p,1));
    assert(!nvg_link_export_sized(1,"func","",(uintptr_t)(mapping+160),32));
    assert(!nvg_link_export(1,"point","",(uintptr_t)(mapping+300)));
    assert(!nvg_link_freeze());
    assert(nvg_link_image(1,(uintptr_t)mapping,sizeof(mapping),&p,1)==16);
    struct nvg_dl_info d={0};
    assert(!nvg_dladdr(mapping+127,&d)&&!nvg_dladdr(mapping+640,&d));
    assert(nvg_dladdr(mapping+165,&d)&&!strcmp(d.fname,"a.so")&&d.fbase==mapping);
    assert(!strcmp(d.sname,"func")&&d.saddr==mapping+160);
    assert(nvg_dladdr(mapping+192,&d)&&!d.sname&&!d.saddr);
    assert(nvg_dladdr(mapping+300,&d)&&!strcmp(d.sname,"point"));
    assert(nvg_dladdr(mapping+301,&d)&&!d.sname);
    assert(!nvg_dl_iterate_phdr(visit,NULL)&&visits==2);
    visits=0;assert(nvg_dl_iterate_phdr(visit,&d)==19&&visits==1);
    nvg_link_reset();assert(!nvg_dladdr(mapping+165,&d));
    visits=0;assert(!nvg_dl_iterate_phdr(visit,NULL)&&!visits);
    puts("ELF_INTROSPECTION_FIXTURE PASS: mapped ranges, sized symbols, header enumeration, callback reentry and reset");
}
