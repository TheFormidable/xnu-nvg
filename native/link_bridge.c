#if defined(__linux__)
#define _GNU_SOURCE 1   /* POSIX 2008 and XSI declarations under -std=c11 (CI host tests) */
#endif
/* Closed namespace preflight. No host dlopen, no filesystem loading,
 * no constructors, no executable permission changes and no implicit unloading. */
#include "link_bridge.h"
#include <pthread.h>
#include <string.h>
#include <limits.h>
#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>
#include <errno.h>
#include <stdatomic.h>
#define MODULES 128
#define SYMBOLS 65536
#define NAME 256
/* deferred: 0 ordinary module; Stage 146 optional module 1 registered-not-loaded, 2 published, 3 refused. */
enum {D_NONE,D_PENDING,D_PUBLISHED,D_REFUSED};
struct module {char name[NAME],soname[NAME],path[4096];unsigned refs;uintptr_t base;size_t span;struct nvg_phdr *phdr;unsigned phnum;struct nvg_link_map map;int deferred;};
struct symbol {unsigned id;char name[NAME],version[NAME];uintptr_t address;size_t size;uintptr_t elf_record;};
static struct module modules[MODULES+1];
static struct symbol symbols[SYMBOLS];
static unsigned count;
static int frozen,worker_scope;
/* Stage 146: one host callback maps, relocates and initialises a deferred module the first time
 * the guest dlopen()s it. Serialised by a recursive lock, like glibc's dl_load_lock, so that the
 * module's own initialiser may dlopen. Late registration is accepted only for a PENDING module. */
static int (*deferred_loader)(unsigned);
static int (*fd_resolver)(int,char*,size_t);   /* Stage 149, see nvg_link_fd_resolver */
static pthread_mutex_t load_lock;
static pthread_once_t load_once=PTHREAD_ONCE_INIT;
static void load_lock_init(void){pthread_mutexattr_t a;pthread_mutexattr_init(&a);pthread_mutexattr_settype(&a,PTHREAD_MUTEX_RECURSIVE);pthread_mutex_init(&load_lock,&a);pthread_mutexattr_destroy(&a);}
static int late(const struct module *m){return m->deferred==D_PENDING;}
static int visible(const struct module *m){return m->deferred==D_NONE||m->deferred==D_PUBLISHED;}
static unsigned main_refs;
#define MAIN_ID (MODULES+1u)
/* Host-only opt-in before freeze. All registered modules form the initial
 * global namespace. No implicit filesystem loading or symbol interposition. */
int nvg_link_enable_worker_scope(void);
static atomic_uint trace_budget;
void nvg_link_trace_enable(void){atomic_store(&trace_budget,256);}
static void trace_link(const char *op,const char *name,const char *version,unsigned flags,int ok){
    unsigned n=atomic_load(&trace_budget);
    while(n&&!atomic_compare_exchange_weak(&trace_budget,&n,n-1)){}
    if(!n)return;
    int saved=errno;
    fprintf(stderr,"NVG_LINK op=%s name=%.255s version=%.255s flags=0x%x ok=%d\n",op,name?name:"(null)",version?version:"",flags,ok);
    fflush(stderr);errno=saved;
}
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static _Thread_local char error[192];
static _Thread_local char returned[192];
static void set_error(const char *s){size_t n=strlen(s);if(n>=sizeof(error))n=sizeof(error)-1;memcpy(error,s,n);error[n]=0;}
void nvg_link_set_error(const char *s){set_error(s);}
char *nvg_dlerror(void){if(!error[0])return NULL;memcpy(returned,error,sizeof(error));error[0]=0;return returned;}
int nvg_link_enable_worker_scope(void){
    pthread_mutex_lock(&lock);
    int rc=frozen?16:0;
    if(!rc)worker_scope=1;
    pthread_mutex_unlock(&lock);return rc;
}
/* Host-only one-time path publication after namespace verification.
 * The caller supplies the same canonical path whose ELF hash was verified.
 * Does not change module lookup names, load files or add providers. */
int nvg_link_worker_path(unsigned id,const char *path){
    if(!id||id>MODULES||!path||path[0]!='/'||strlen(path)>=4096)return 22;
    pthread_mutex_lock(&lock);
    struct module *m=&modules[id];int rc=22;
    if(worker_scope&&frozen&&m->map.dynamic&&!m->path[0]){
        const char *leaf=strrchr(path,'/');
        if(leaf&&!strcmp(leaf+1,m->name)){
            strcpy(m->path,path);m->map.name=m->path;rc=0;
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* Stage 149: the real file path of a deferred module, published by the host loader while the module is being
 * loaded (pending, before nvg_link_publish), once. glibc's dladdr gives dli_fname = l_name = the path the object was
 * loaded from; NGX's core takes its own directory from it to find the driver's builtin snippets next to it
 * (2508c38b:docs/historico/diseno/ngx-analisis.md 2.6). The leaf must be the module's registered name: lookup names, dlopen rules and
 * dl_iterate_phdr names do not change, and no file is opened here. */
int nvg_link_late_path(unsigned id,const char *path){
    if(!id||id>MODULES||!path||path[0]!='/'||strlen(path)>=4096)return 22;
    pthread_mutex_lock(&lock);
    struct module *m=&modules[id];int rc=22;
    if(frozen&&late(m)&&m->map.dynamic&&!m->path[0]){
        const char *leaf=strrchr(path,'/');
        if(leaf&&!strcmp(leaf+1,m->name)){strcpy(m->path,path);m->map.name=m->path;rc=0;}
    }
    pthread_mutex_unlock(&lock);return rc;
}
static int valid(const char *s){return s&&*s&&strlen(s)<NAME;}
static int basename_ok(const char *s){return valid(s)&&!strchr(s,'/');}
int nvg_link_register(unsigned id,const char *name,const char *soname){
    if(!id||id>MODULES||!basename_ok(name)||!basename_ok(soname))return 22;
    pthread_mutex_lock(&lock);
    int rc=0;
    if(frozen||modules[id].name[0])rc=16;
    for(unsigned i=1;!rc&&i<=MODULES;i++)if(modules[i].name[0]&&
        (!strcmp(name,modules[i].name)||!strcmp(name,modules[i].soname)||
        !strcmp(soname,modules[i].name)||!strcmp(soname,modules[i].soname)))rc=17;
    if(!rc){strcpy(modules[id].name,name);strcpy(modules[id].soname,soname);}
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_link_export_sized(unsigned id,const char *name,const char *version,uintptr_t address,size_t size){
    if(!id||id>MODULES||!valid(name)||!version||strlen(version)>=NAME||!address)return 22;
    pthread_mutex_lock(&lock);int rc=0;
    if((frozen&&!late(&modules[id]))||!modules[id].name[0])rc=22;
    else if(count>=SYMBOLS)rc=12;
    for(unsigned i=0;!rc&&i<count;i++)
        if(symbols[i].id==id&&!strcmp(symbols[i].name,name)&&!strcmp(symbols[i].version,version))rc=17;
    if(!rc){struct symbol *s=&symbols[count++];s->id=id;s->address=address;s->size=size;strcpy(s->name,name);strcpy(s->version,version);}
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_link_export(unsigned id,const char *name,const char *version,uintptr_t address){
    return nvg_link_export_sized(id,name,version,address,0);
}
int nvg_link_image(unsigned id,uintptr_t base,size_t span,const struct nvg_phdr *p,unsigned n){
    if(!id||id>MODULES||!base||!span||span>2048ull*1024u*1024u||
       span>UINTPTR_MAX-base||!p||!n||n>1024)return 22;
    unsigned loads=0;
    for(unsigned i=0;i<n;i++)if(p[i].type==1){
        if(p[i].filesz>p[i].memsz||p[i].vaddr>span||p[i].memsz>span-p[i].vaddr)return 22;
        if(p[i].memsz)loads++;
    }
    if(!loads)return 22;
    struct nvg_phdr *copy=malloc(n*sizeof(*copy));if(!copy)return 12;
    memcpy(copy,p,n*sizeof(*copy));
    pthread_mutex_lock(&lock);int rc=0;
    struct module *m=&modules[id];
    if((frozen&&!late(m))||!m->name[0]||m->phdr)rc=16;
    for(unsigned i=1;!rc&&i<=MODULES;i++){
        struct module *o=&modules[i];
        if(o->phdr&&base<o->base+o->span&&o->base<base+span)rc=17;
    }
    if(!rc){m->base=base;m->span=span;m->phdr=copy;m->phnum=n;copy=NULL;}
    pthread_mutex_unlock(&lock);free(copy);return rc;
}
static const struct nvg_phdr *segment(const struct module *m,uintptr_t addr){
    if(!m->phdr||addr<m->base||addr-m->base>=m->span)return NULL;
    uint64_t v=addr-m->base;
    for(unsigned i=0;i<m->phnum;i++){
        const struct nvg_phdr *p=&m->phdr[i];
        if(p->type==1&&v>=p->vaddr&&v-p->vaddr<p->memsz)return p;
    }
    return NULL;
}
int nvg_link_dynamic(unsigned id,uintptr_t address){
    if(!id||id>MODULES||!address)return 22;
    pthread_mutex_lock(&lock);
    struct module *m=&modules[id];const struct nvg_phdr *p=segment(m,address);
    int rc=22;
    if((!frozen||late(m))&&p&&!m->map.dynamic&&address-m->base-p->vaddr<=p->memsz&&
       p->memsz-(address-m->base-p->vaddr)>=16){
        for(unsigned i=0;i<m->phnum;i++)if(m->phdr[i].type==2&&m->phdr[i].vaddr==address-m->base&&m->phdr[i].filesz>=16){
            m->map=(struct nvg_link_map){m->base,m->name,(void*)address,NULL,NULL};rc=0;break;
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_link_symbol_record(unsigned id,const char *name,uintptr_t address,uintptr_t record){
    if(!id||id>MODULES||!name||!record)return 22;
    pthread_mutex_lock(&lock);
    struct module *m=&modules[id];const struct nvg_phdr *p=segment(m,record);
    int rc=22;
    if((!frozen||late(m))&&p&&p->memsz-(record-m->base-p->vaddr)>=24)
        for(unsigned j=0;j<count;j++){
            struct symbol *s=&symbols[j];
            if(s->id==id&&s->address==address&&!s->version[0]&&!strcmp(s->name,name)&&!s->elf_record){
                s->elf_record=record;rc=0;break;
            }
        }
    pthread_mutex_unlock(&lock);return rc;
}
static int address_info(const void *ptr,struct nvg_dl_info *out,void **extra,int flag){
    if(!out||(flag&&(!extra||(flag!=1&&flag!=2))))return 0;
    uintptr_t addr=(uintptr_t)ptr;struct nvg_dl_info result={0};int found=0;void *detail=NULL;
    pthread_mutex_lock(&lock);
    if(frozen)for(unsigned i=1;i<=MODULES;i++){
        struct module *m=&modules[i];const struct nvg_phdr *p=visible(m)?segment(m,addr):NULL;
        if(!p)continue;
        result.fname=m->path[0]?m->path:m->name;
        uint64_t first=UINT64_MAX;
        for(unsigned j=0;j<m->phnum;j++)
            if(m->phdr[j].type==1&&m->phdr[j].memsz&&m->phdr[j].vaddr<first)first=m->phdr[j].vaddr;
        result.fbase=(void*)(m->base+(first&~UINT64_C(4095)));
        const struct symbol *best=NULL;
        for(unsigned j=0;j<count;j++){
            const struct symbol *s=&symbols[j];
            if(s->id!=i||s->address>addr||segment(m,s->address)!=p)continue;
            uintptr_t distance=addr-s->address;
            if(distance&&distance>=s->size)continue;
            if(!best||s->address>best->address)best=s;
        }
        if(best){result.sname=best->name;result.saddr=(void*)best->address;}
        if(flag==1)detail=best?(void*)best->elf_record:NULL;
        if(flag==2){if(!m->map.dynamic)break;detail=&m->map;}
        found=1;break;
    }
    pthread_mutex_unlock(&lock);
    if(found){*out=result;if(extra)*extra=detail;}
    return found;
}
/* Diagnostics only: a virtual provider function has a real callable
 * address, but no ELF image or private glibc loader metadata. */
static void trace_address(const void *ptr,int flag,int found,const void *caller){
    unsigned n=atomic_load(&trace_budget);
    while(n&&!atomic_compare_exchange_weak(&trace_budget,&n,n-1)){}
    if(!n)return;
    char provider[NAME]="",name[NAME]="",owner[NAME]="",source[NAME]="";
    uintptr_t offset=0,caller_offset=0;
    pthread_mutex_lock(&lock);
    if(frozen)for(unsigned i=1;i<=MODULES;i++){
        if(!visible(&modules[i]))continue;
        if(segment(&modules[i],(uintptr_t)ptr)){memcpy(owner,modules[i].name,NAME);offset=(uintptr_t)ptr-modules[i].base;}
        if(segment(&modules[i],(uintptr_t)caller)){memcpy(source,modules[i].name,NAME);caller_offset=(uintptr_t)caller-modules[i].base;}
    }
    if(frozen)for(unsigned i=0;i<count;i++){
        const struct symbol *s=&symbols[i];
        if(s->address==(uintptr_t)ptr&&!s->version[0]){
            memcpy(provider,modules[s->id].name,NAME);
            memcpy(name,s->name,NAME);break;
        }
    }
    pthread_mutex_unlock(&lock);
    int saved=errno;
    fprintf(stderr,"NVG_LINK_ADDRESS ptr=%p flag=%d ok=%d known_provider=%s known_symbol=%s owner=%s offset=0x%llx caller_module=%s caller_offset=0x%llx\n",
            ptr,flag,found,provider,name,owner,(unsigned long long)offset,source,(unsigned long long)caller_offset);
    fflush(stderr);errno=saved;
}
/* For fatal reports from the ABI runtime (guest heap provenance in linux_runtime.c): the
 * registered module holding addr and its offset. Never blocks, since the caller is about to
 * abort: a registry lock held elsewhere (or by this thread) answers "not found". */
int nvg_link_name_address(uintptr_t addr,char *name,size_t len,uintptr_t *offset){
    if(!name||!len||!offset||pthread_mutex_trylock(&lock))return 0;
    int found=0;
    for(unsigned i=1;i<=MODULES&&!found;i++){
        const struct module *m=&modules[i];
        if(m->phdr&&addr>=m->base&&addr-m->base<m->span){snprintf(name,len,"%s",m->name);*offset=addr-m->base;found=1;}
    }
    pthread_mutex_unlock(&lock);return found;
}
int nvg_dladdr(const void *ptr,struct nvg_dl_info *out){
    int rc=address_info(ptr,out,NULL,0);trace_address(ptr,0,rc,__builtin_return_address(0));return rc;
}
int nvg_dladdr1(const void *ptr,struct nvg_dl_info *out,void **extra,int flag){
    if(flag!=1&&flag!=2)return 0;
    int rc=address_info(ptr,out,extra,flag);trace_address(ptr,flag,rc,__builtin_return_address(0));return rc;
}
int nvg_dl_iterate_phdr(int (*callback)(struct nvg_phdr_info *,size_t,void *),void *arg){
    if(!callback)return -1;
    struct nvg_phdr_info snapshot[MODULES];unsigned n=0;
    pthread_mutex_lock(&lock);
    if(frozen)for(unsigned i=1;i<=MODULES;i++){
        const struct module *m=&modules[i];
        if(m->phdr&&visible(m))snapshot[n++]=(struct nvg_phdr_info){m->base,m->name,m->phdr,(uint16_t)m->phnum};
    }
    pthread_mutex_unlock(&lock);
    /* Immutable registry, externally serialized reset. Callbacks may query
     * the namespace recursively. Report only the historical 32-byte prefix:
     * modern TLS/adds/subs fields are not yet implemented. */
    for(unsigned i=0;i<n;i++){
        int rc=callback(&snapshot[i],sizeof(snapshot[i]),arg);if(rc)return rc;
    }
    return 0;
}
int nvg_link_freeze(void){
    pthread_mutex_lock(&lock);
    if(!frozen){
        struct nvg_link_map *prev=NULL;
        for(unsigned i=1;i<=MODULES;i++)if(modules[i].map.dynamic&&visible(&modules[i])){
            struct nvg_link_map *m=&modules[i].map;m->prev=prev;
            if(prev)prev->next=m;
            prev=m;
        }
        frozen=1;
    }
    pthread_mutex_unlock(&lock);return 0;
}
/* Stage 146, host only, before freeze: reserve a module name that is loaded on first dlopen. */
int nvg_link_defer(unsigned id,const char *name,const char *soname,int (*loader)(unsigned)){
    if(!loader)return 22;
    int rc=nvg_link_register(id,name,soname);if(rc)return rc;
    pthread_mutex_lock(&lock);
    if(frozen||(deferred_loader&&deferred_loader!=loader))rc=16;
    else{modules[id].deferred=D_PENDING;deferred_loader=loader;}
    pthread_mutex_unlock(&lock);return rc;
}
/* Called by the loader callback once the module is mapped, relocated, protected and registered:
 * from here on dlsym/dladdr/dl_iterate_phdr see it (its initialiser runs after this, as in glibc). */
int nvg_link_publish(unsigned id){
    if(!id||id>MODULES)return 22;
    pthread_mutex_lock(&lock);
    struct module *m=&modules[id];int rc=22;
    if(frozen&&late(m)&&m->phdr&&m->map.dynamic){
        struct nvg_link_map *tail=NULL;
        for(unsigned i=1;i<=MODULES;i++)if(i!=id&&modules[i].map.dynamic&&visible(&modules[i])&&!modules[i].map.next)tail=&modules[i].map;
        m->map.prev=tail;m->map.next=NULL;if(tail)tail->next=&m->map;
        m->deferred=D_PUBLISHED;rc=0;
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* Stage 149: publish a deferred module that has no ELF image: its exports are host functions (xnu-nvg's own NVML,
 * native/nvml). Only names registered with nvg_link_export_sized under this id become visible; no phdr, no link map
 * entry, so dladdr and dl_iterate_phdr never report it and nothing pretends to be an ELF object. */
int nvg_link_publish_native(unsigned id){
    if(!id||id>MODULES)return 22;
    pthread_mutex_lock(&lock);
    struct module *m=&modules[id];int rc=22,exports=0;
    for(unsigned j=0;j<count;j++)if(symbols[j].id==id)exports++;
    if(frozen&&late(m)&&!m->phdr&&!m->map.dynamic&&exports){m->deferred=D_PUBLISHED;rc=0;}
    pthread_mutex_unlock(&lock);return rc;
}
/* 0 ordinary or unknown, 1 pending, 2 published, 3 refused. */
int nvg_link_deferred_state(unsigned id){
    if(!id||id>MODULES)return 0;
    pthread_mutex_lock(&lock);int d=modules[id].deferred;pthread_mutex_unlock(&lock);return d;
}
/* Host-only teardown: all users must be quiescent, no guest threads active. */
void nvg_link_reset(void){
    pthread_mutex_lock(&lock);for(unsigned i=1;i<=MODULES;i++)free(modules[i].phdr);
    memset(modules,0,sizeof(modules));memset(symbols,0,sizeof(symbols));
    count=0;frozen=0;worker_scope=0;main_refs=0;deferred_loader=NULL;fd_resolver=NULL;pthread_mutex_unlock(&lock);error[0]=0;
}
static unsigned handle_id(void *handle){
    if(worker_scope&&handle==&main_refs&&main_refs)return MAIN_ID;
    for(unsigned i=1;i<=MODULES;i++)if(handle==&modules[i]&&modules[i].refs)return i;
    return 0;
}
/* Stage 149: dlopen("/proc/self/fd/N"). NGX copies a snippet it has verified (its .nvsig, against the system CA
 * store) into an unlinked mkstemp file and dlopen()s that descriptor, so the image it checked is the image it loads.
 * There is no path to load from: the host resolver (nvg_loader.c) reads the guest descriptor's content and names
 * the registered module whose pinned SHA-256 it equals. Anything else is refused; nothing is mapped from the fd. */
int nvg_link_fd_resolver(int (*fn)(int,char*,size_t)){
    pthread_mutex_lock(&lock);
    int rc=(frozen||!fn||(fd_resolver&&fd_resolver!=fn))?16:0;if(!rc)fd_resolver=fn;
    pthread_mutex_unlock(&lock);return rc;
}
static int proc_self_fd(const char *s){
    if(strncmp(s,"/proc/self/fd/",14))return -1;
    s+=14;size_t n=strlen(s);if(!n||n>9||(n>1&&*s=='0'))return -1;
    int v=0;for(;*s;s++){if(*s<'0'||*s>'9')return -1;v=v*10+(*s-'0');}
    return v;
}
void *nvg_dlopen(const char *name,int flags){
    char via[NAME];int pfd=name?proc_self_fd(name):-1;
    if(pfd>=0){
        pthread_mutex_lock(&lock);int (*fn)(int,char*,size_t)=frozen?fd_resolver:NULL;pthread_mutex_unlock(&lock);
        memset(via,0,sizeof via);
        if(!fn||fn(pfd,via,sizeof via)||!memchr(via,0,sizeof via)||!basename_ok(via)){
            set_error("descriptor is not the image of a registered module");trace_link("dlopen",name,NULL,(unsigned)flags,0);return NULL;
        }
        trace_link("dlopen_fd",name,via,(unsigned)flags,1);
        name=via;
    }
    /* RTLD_GLOBAL is meaningful only in the opt-in closed worker scope.
     * Every registered provider is in that scope from startup. */
    pthread_mutex_lock(&lock);
    void *out=NULL;
    unsigned mask=worker_scope?0x1107u:0x1007u;
    if((name?!basename_ok(name):!worker_scope)||((unsigned)flags&~mask)||
       ((flags&3)!=1&&(flags&3)!=2)){
        pthread_mutex_unlock(&lock);
        set_error("unsupported dlopen name or flags");trace_link("dlopen",name,NULL,(unsigned)flags,0);return NULL;
    }
    int refused=0;
    if(frozen){
        if(!name){
            if(main_refs<UINT_MAX){main_refs++;out=&main_refs;}
        }else for(unsigned i=1;i<=MODULES;i++)if(modules[i].name[0]&&
            (!strcmp(name,modules[i].name)||!strcmp(name,modules[i].soname))){
            if(modules[i].deferred==D_PENDING){
                pthread_mutex_unlock(&lock);
                pthread_once(&load_once,load_lock_init);
                pthread_mutex_lock(&load_lock);
                pthread_mutex_lock(&lock);int pending=modules[i].deferred==D_PENDING;pthread_mutex_unlock(&lock);
                if(pending){
                    int rc=deferred_loader?deferred_loader(i):-1;
                    pthread_mutex_lock(&lock);
                    if(rc||modules[i].deferred!=D_PUBLISHED)modules[i].deferred=D_REFUSED;
                    pthread_mutex_unlock(&lock);
                }
                pthread_mutex_unlock(&load_lock);
                pthread_mutex_lock(&lock);
            }
            if(modules[i].deferred==D_REFUSED){refused=1;break;}
            if(modules[i].refs<UINT_MAX){modules[i].refs++;out=&modules[i];}break;
        }
    }
    pthread_mutex_unlock(&lock);
    if(!out)set_error(refused?"optional module refused by the host loader":"module not registered in ELF namespace");
    trace_link("dlopen",name,NULL,(unsigned)flags,out!=NULL);return out;
}
static void *lookup(void *h,const char *name,const char *version){
    if(!valid(name)){set_error("invalid symbol");trace_link("lookup",name,version,0,0);return NULL;}
    pthread_mutex_lock(&lock);
    unsigned id=(!h&&worker_scope)?MAIN_ID:handle_id(h);
    uintptr_t out=0;int ambiguous=0;
    if(frozen&&id)for(unsigned i=0;i<count;i++){
        struct symbol *s=&symbols[i];
        if(!visible(&modules[s->id]))continue;
        if((id==MAIN_ID||s->id==id)&&!strcmp(s->name,name)&&!strcmp(s->version,version)){
            if(!out)out=s->address;
            else if(out!=s->address){ambiguous=1;out=0;break;}
        }
    }
    pthread_mutex_unlock(&lock);
    if(!out)set_error(ambiguous?"ambiguous global symbol":"symbol/version not registered in handle");
    trace_link("lookup",name,version,id,out!=0);
    return (void*)out;
}
void *nvg_dlsym(void *h,const char *name){return lookup(h,name,"");}
void *nvg_dlvsym(void *h,const char *name,const char *version){
    if(!valid(version)){set_error("invalid symbol version");trace_link("dlvsym",name,version,0,0);return NULL;}
    return lookup(h,name,version);
}
int nvg_dlclose(void *h){
    pthread_mutex_lock(&lock);unsigned id=handle_id(h);
    if(id==MAIN_ID)main_refs--;
    else if(id)modules[id].refs--;
    pthread_mutex_unlock(&lock);
    if(!id){set_error("invalid or closed module handle");return -1;}return 0;
}
/* Explicit guest destructor registry: independent from Darwin atexit.
 * Single-threaded or externally serialized finalization is required.
 * No automatic callback at host process exit. */
#define DTORS 16384
struct dtor {void (*fn)(void*);void *arg,*dso;};
static struct dtor dtors[DTORS];
static unsigned used;
static pthread_mutex_t dlock=PTHREAD_MUTEX_INITIALIZER;
int nvg___cxa_atexit(void (*fn)(void*),void *arg,void *dso){
    if(!fn)return -1;
    pthread_mutex_lock(&dlock);
    if(used==DTORS){pthread_mutex_unlock(&dlock);return -1;}
    dtors[used++]=(struct dtor){fn,arg,dso};
    pthread_mutex_unlock(&dlock);return 0;
}
void nvg___cxa_finalize(void *dso){
    for(;;){
        struct dtor next={0};
        pthread_mutex_lock(&dlock);
        for(unsigned i=used;i>0;i--){
            struct dtor *d=&dtors[i-1];
            if(d->fn&&(!dso||d->dso==dso)){next=*d;d->fn=NULL;break;}
        }
        pthread_mutex_unlock(&dlock);
        if(!next.fn)return;
        next.fn(next.arg);
    }
}
