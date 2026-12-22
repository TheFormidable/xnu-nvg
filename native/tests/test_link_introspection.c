#include "../link_bridge.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static _Alignas(4096) unsigned char mapping[8192],other[4096];
static unsigned visits;
static int visit(struct nvg_phdr_info *p,size_t n,void *arg){
    assert(n==32&&p->phnum==(visits==2?2:1)&&p->phdr[0].type==1);
    if(visits<2)assert(p->addr==(uintptr_t)(visits?other:mapping));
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
    /* This fixture uses one load and one dynamic header on a third image. */
    static _Alignas(4096) unsigned char third[4096];
    struct nvg_phdr ph[2]={{.type=1,.flags=6,.vaddr=0,.filesz=512,.memsz=512,.align=4096},
        {.type=2,.flags=6,.vaddr=64,.filesz=16,.memsz=16,.align=8}};
    assert(!nvg_link_register(3,"c.so","c.so"));
    assert(!nvg_link_image(3,(uintptr_t)third,sizeof(third),ph,2));
    assert(nvg_link_dynamic(3,(uintptr_t)third+32)==22);
    assert(!nvg_link_dynamic(3,(uintptr_t)third+64));
    assert(!nvg_link_export_sized(3,"real","",(uintptr_t)third+256,32));
    assert(!nvg_link_symbol_record(3,"real",(uintptr_t)third+256,(uintptr_t)third+128));
    assert(!nvg_link_freeze());
    assert(nvg_link_image(1,(uintptr_t)mapping,sizeof(mapping),&p,1)==16);
    struct nvg_dl_info d={0};
    assert(!nvg_dladdr(mapping+127,&d)&&!nvg_dladdr(mapping+640,&d));
    assert(nvg_dladdr(mapping+165,&d)&&!strcmp(d.fname,"a.so")&&d.fbase==mapping);
    assert(!strcmp(d.sname,"func")&&d.saddr==mapping+160);
    assert(nvg_dladdr(mapping+192,&d)&&!d.sname&&!d.saddr);
    assert(nvg_dladdr(mapping+300,&d)&&!strcmp(d.sname,"point"));
    assert(nvg_dladdr(mapping+301,&d)&&!d.sname);
    void *extra=NULL;
    assert(nvg_dladdr1(third+260,&d,&extra,1)&&extra==third+128&&!strcmp(d.sname,"real"));
    assert(nvg_dladdr1(third+260,&d,&extra,2));
    struct nvg_link_map *lm=extra;
    assert(lm->addr==(uintptr_t)third&&lm->dynamic==third+64&&!strcmp(lm->name,"c.so")&&!lm->next&&!lm->prev);
    assert(!nvg_dladdr1(third+260,&d,&extra,99));
    assert(nvg_dladdr1(third+400,&d,&extra,1)&&!extra);
    puts("ELF_DLADDR1_FIXTURE PASS: real symbol record address and link_map prefix");
    assert(!nvg_dl_iterate_phdr(visit,NULL)&&visits==3);
    visits=0;assert(nvg_dl_iterate_phdr(visit,&d)==19&&visits==1);
    nvg_link_reset();assert(!nvg_dladdr(mapping+165,&d));
    visits=0;assert(!nvg_dl_iterate_phdr(visit,NULL)&&!visits);
    puts("ELF_INTROSPECTION_FIXTURE PASS: mapped ranges, sized symbols, header enumeration, callback reentry and reset");
}
