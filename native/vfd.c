/* Stage 14: internal capability-only virtual descriptor registry.
 * No syscall or ioctl forwarding. Serialize callbacks, no reentrancy. */
#include "vfd.h"
#include <pthread.h>
#include <string.h>
#define MAX 128
struct object {uintptr_t cookie;unsigned refs;int device;unsigned parent_plus_one;uint32_t root;int root_uncertain;};
struct handle {nvg_vfd token;unsigned object;};
static struct object objects[MAX];
static struct handle handles[MAX];
static struct nvg_vfd_ops ops;
static void *context;
static nvg_version_query_fn version_query;
static nvg_card_query_fn card_query;
static nvg_device_open_fn device_open;
static nvg_index_fn index_query;
static nvg_register_fn register_query;
static nvg_root_alloc_fn root_alloc;
static nvg_root_free_fn root_free;
static int ready;
static uint64_t next=1;
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static int slot(void){for(int i=0;i<MAX;i++)if(!handles[i].token)return i;return -1;}
static int find(nvg_vfd fd){if(fd)for(int i=0;i<MAX;i++)if(handles[i].token==fd)return i;return -1;}
static int issue(int i,unsigned j,nvg_vfd *out){
    if(!next)return 24;
    handles[i]=(struct handle){next++,j};objects[j].refs++;
    *out=handles[i].token;return 0;
}
int nvg_vfd_init_roots(const struct nvg_vfd_ops *o,void *ctx,nvg_version_query_fn query,nvg_card_query_fn card,nvg_device_open_fn device,nvg_index_fn index,nvg_register_fn reg,nvg_root_alloc_fn alloc,nvg_root_free_fn free_root){
    if(!o||!o->open_control||!o->caps||!o->close||(device&&!index)||(reg&&(!device||!index))||(!alloc!=!free_root))return 22;
    pthread_mutex_lock(&lock);
    int rc=ready?16:0;
    if(!rc){ops=*o;context=ctx;version_query=query;card_query=card;device_open=device;index_query=index;register_query=reg;root_alloc=alloc;root_free=free_root;ready=1;}
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_vfd_init_registration(const struct nvg_vfd_ops *o,void *ctx,nvg_version_query_fn query,nvg_card_query_fn card,nvg_device_open_fn device,nvg_index_fn index,nvg_register_fn reg){
    return nvg_vfd_init_roots(o,ctx,query,card,device,index,reg,NULL,NULL);
}
int nvg_vfd_init_devices(const struct nvg_vfd_ops *o,void *ctx,nvg_version_query_fn query,nvg_card_query_fn card,nvg_device_open_fn device,nvg_index_fn index){
    return nvg_vfd_init_registration(o,ctx,query,card,device,index,NULL);
}
int nvg_vfd_init_queries(const struct nvg_vfd_ops *o,void *ctx,nvg_version_query_fn query,nvg_card_query_fn card){
    return nvg_vfd_init_devices(o,ctx,query,card,NULL,NULL);
}
int nvg_vfd_init_version(const struct nvg_vfd_ops *o,void *ctx,nvg_version_query_fn query){
    return nvg_vfd_init_queries(o,ctx,query,NULL);
}
int nvg_vfd_init(const struct nvg_vfd_ops *o,void *ctx){
    return nvg_vfd_init_version(o,ctx,NULL);
}
int nvg_vfd_version(nvg_vfd fd,struct nvg_rm_version *out){
    if(!out)return 14;
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        rc=objects[handles[i].object].device?25:95;
        if(rc==95&&version_query){
            struct nvg_rm_version response={.cmd=NVG_VERSION_QUERY};
            rc=version_query(context,objects[handles[i].object].cookie,&response);
            if(!rc){
                if(response.cmd!=NVG_VERSION_QUERY||response.reply!=1||
                   !response.version[0]||!memchr(response.version,0,sizeof(response.version)))rc=5;
                else *out=response;
            }
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_vfd_card(nvg_vfd fd,struct nvg_rm_card *out){
    if(!out)return 14;
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        rc=objects[handles[i].object].device?25:95;
        if(rc==95&&card_query){
            struct nvg_rm_card card={0};
            rc=card_query(context,objects[handles[i].object].cookie,&card);
            if(!rc){
                if(card.valid!=1||card.pci.vendor_id!=0x10de||!card.pci.device_id||
                   card.pci.slot>31||card.pci.function>7||card.minor_number!=0)rc=5;
                else{
                    memset(card.pad0,0,sizeof(card.pad0));card.pci.pad0=0;
                    card.pad1=0;memset(card.pad2,0,sizeof(card.pad2));
                    *out=card;
                }
            }
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_vfd_open(const char *path,int flags,nvg_vfd *out){
    if(!path||!out)return 22;
    /* Only control and Linux O_RDWR, optional O_CLOEXEC / O_LARGEFILE.
     * Tokens are process-local and never inherited. */
    int device=!strcmp(path,"/dev/nvidia0");
    if(!device&&strcmp(path,"/dev/nvidiactl"))return 19;
    if((flags&3)!=2||(flags&~(3|0x80000|0x8000)))return 22;
    pthread_mutex_lock(&lock);
    int rc=0,i=slot(),j;
    for(j=0;j<MAX&&objects[j].refs;j++){}
    if(!ready||(device&&!device_open))rc=19;
    else if(i<0||j==MAX||!next)rc=24;
    else{
        uintptr_t cookie=0;rc=device?device_open(context,&cookie):ops.open_control(context,&cookie);
        if(!rc){
            objects[j].cookie=cookie;objects[j].device=device;
            rc=issue(i,(unsigned)j,out);
            if(rc){ops.close(context,cookie);objects[j].cookie=0;}
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_vfd_dup(nvg_vfd fd,nvg_vfd *out){
    if(!out)return 22;
    pthread_mutex_lock(&lock);
    int i=find(fd),j=slot(),rc;
    if(!ready||i<0)rc=9;
    else if(j<0)rc=24;
    else rc=issue(j,handles[i].object,out);
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_vfd_caps(nvg_vfd fd,uint64_t *out){
    if(!out)return 22;
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0&&objects[handles[i].object].device)rc=25;
    else if(ready&&i>=0){
        uint64_t caps=0;
        rc=ops.caps(context,objects[handles[i].object].cookie,&caps);
        if(!rc)*out=caps;
    }
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_vfd_index(nvg_vfd fd,uint32_t *out){
    if(!out)return 14;
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        rc=95;
        if(index_query){
            uint32_t index=0;
            rc=index_query(context,objects[handles[i].object].cookie,&index);
            if(!rc){if(index>INT32_MAX)rc=5;else *out=index;}
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* One directed edge device -> control, never guest fd numbers in RM.
 * Pin parent even on transport failure: RM may have committed before a
 * malformed reply. Retrying on that device is refused; close to recover. */
int nvg_vfd_register(nvg_vfd child,nvg_vfd parent){
    pthread_mutex_lock(&lock);
    int i=find(child),j=find(parent),rc=9;
    if(ready&&i>=0&&j>=0){
        unsigned ci=handles[i].object,pi=handles[j].object;
        struct object *c=&objects[ci],*p=&objects[pi];
        if(!c->device||p->device||ci==pi)rc=22;
        else if(c->parent_plus_one)rc=16;
        else if(!register_query)rc=95;
        else{
            uint32_t index=0;
            rc=index_query(context,p->cookie,&index);
            if(!rc&&index>INT32_MAX)rc=5;
            if(!rc){
                c->parent_plus_one=pi+1;p->refs++;
                rc=register_query(context,c->cookie,index);
            }
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* A single generated root per control object, shared by aliases.
 * Only explicit NV01_ROOT_CLIENT, zero root/parent/object/params/size.
 * Preserve RM status separately from transport errno. Ambiguous
 * transport results poison the allocation state until final close. */
int nvg_vfd_root_alloc(nvg_vfd fd,struct nvg_rm_alloc *arg){
    if(!arg)return 14;
    if(arg->cls!=NVG_ROOT_CLIENT||arg->root||arg->parent||arg->object||arg->params||arg->size)return 95;
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        if(o->device)rc=25;
        else if(!root_alloc)rc=95;
        else if(o->root||o->root_uncertain)rc=16;
        else{
            struct nvg_rm_alloc response={.cls=NVG_ROOT_CLIENT,.status=UINT32_MAX};
            rc=root_alloc(context,o->cookie,&response);
            if(!rc&&(response.cls!=NVG_ROOT_CLIENT||response.parent||response.params||response.size||
                      response.status==UINT32_MAX||
                      (!response.status&&(!response.object||(response.root&&response.root!=response.object)))))rc=5;
            if(rc)o->root_uncertain=1;
            else{
                if(!response.status)o->root=response.object;
                else if(response.object||response.root){o->root_uncertain=1;rc=5;}
                if(!rc)*arg=response;
            }
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_vfd_root_free(nvg_vfd fd,struct nvg_rm_free *arg){
    if(!arg)return 14;
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        unsigned j=handles[i].object;struct object *o=&objects[j];
        if(o->device)rc=25;
        else if(!root_free)rc=95;
        else if(o->root_uncertain)rc=16;
        else if(!o->root||arg->root!=o->root||arg->object!=o->root||arg->parent)rc=22;
        else{
            rc=0;
            for(unsigned k=0;k<MAX;k++)if(objects[k].refs&&objects[k].parent_plus_one==j+1){rc=16;break;}
            if(!rc){
                struct nvg_rm_free response={.root=o->root,.object=o->root,.status=UINT32_MAX};
                rc=root_free(context,o->cookie,&response);
                if(!rc&&(response.root!=o->root||response.object!=o->root||response.parent||
                         response.status==UINT32_MAX))rc=5;
                if(rc)o->root_uncertain=1;
                else{if(!response.status)o->root=0;*arg=response;}
            }
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
static void release_object(unsigned j){
    struct object *o=&objects[j];
    if(!--o->refs){
        unsigned parent=o->parent_plus_one;
        ops.close(context,o->cookie);
        memset(o,0,sizeof(*o));
        if(parent)release_object(parent-1);
    }
}
int nvg_vfd_close(nvg_vfd fd){
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        unsigned object=handles[i].object;
        handles[i]=(struct handle){0,0};
        release_object(object);
        rc=0;
    }
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_vfd_shutdown(void){
    pthread_mutex_lock(&lock);
    int rc=0;
    for(int i=0;i<MAX;i++)if(handles[i].token){rc=16;break;}
    if(!rc){ready=0;context=NULL;version_query=NULL;card_query=NULL;device_open=NULL;index_query=NULL;register_query=NULL;root_alloc=NULL;root_free=NULL;memset(&ops,0,sizeof(ops));}
    pthread_mutex_unlock(&lock);return rc;
}
