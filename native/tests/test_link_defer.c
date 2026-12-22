/* Stage 146: deferred (optional) module in the closed link namespace. */
#include "../link_bridge.h"
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
static int base_value=1,late_value=2,calls,refuse,reentered,with_path;
static unsigned char image[8192],base_image[8192];
static struct nvg_phdr ph[2];
static void *seen_handle;
static int cb(struct nvg_phdr_info *i,size_t n,void *arg){(void)n;if(!strcmp(i->name,"libopt.so.1.0"))++*(int*)arg;return 0;}
static int loader(unsigned id){
    calls++;
    if(refuse)return -1;
    /* while not yet published the module is invisible */
    assert(!nvg_dlsym(NULL,"late_value"));
    assert(!nvg_link_image(id,(uintptr_t)image,sizeof image,ph,2));
    assert(!nvg_link_dynamic(id,(uintptr_t)image+4096));
    assert(!nvg_link_export_sized(id,"late_value","",(uintptr_t)&late_value,4));
    int k=0;nvg_dl_iterate_phdr(cb,&k);assert(k==0);
    if(with_path){
        assert(nvg_link_late_path(id,"drv/libopt.so.1.0")==22);          /* relative */
        assert(nvg_link_late_path(id,"/drv/libopt.so.1")==22);           /* leaf is not the module name */
        assert(nvg_link_late_path(id,"/drv/libopt.so.1.0/")==22);
        assert(nvg_link_late_path(1,"/drv/base.so")==22);                /* not a deferred module */
        assert(!nvg_link_late_path(id,"/drv dir/t\xc3\xadtulo/libopt.so.1.0"));
        assert(nvg_link_late_path(id,"/other/libopt.so.1.0")==22);       /* once */
    }
    assert(!nvg_link_publish(id));
    if(with_path)assert(nvg_link_late_path(id,"/x/libopt.so.1.0")==22);   /* published: too late */
    assert(nvg_link_publish(id)==22);
    /* its initialiser may dlopen itself (recursive load lock, already published) */
    seen_handle=nvg_dlopen("libopt.so.1",2);assert(seen_handle);reentered=1;
    return 0;
}
static int native_fn(void){return 42;}
static int native_loader(unsigned id){
    calls++;
    assert(nvg_link_publish_native(id)==22);   /* no exports yet */
    assert(!nvg_link_export_sized(id,"nvmlInit_v2","",(uintptr_t)native_fn,0));
    assert(nvg_link_publish(id)==22);          /* not an ELF image */
    assert(!nvg_link_publish_native(id));
    assert(nvg_link_publish_native(id)==22);
    return 0;
}
static void *racer(void *p){(void)p;void *h=nvg_dlopen("libopt.so.1",2);assert(h);return h;}
static int resolved;
static int fd_resolver_fixture(int fd,char *name,size_t cap){
    resolved++;
    if(fd==47){snprintf(name,cap,"libnvidia-ml.so.1");return 0;}
    if(fd==49){snprintf(name,cap,"../libnvidia-ml.so.1");return 0;}
    return 2;
}
static int other_resolver(int fd,char *name,size_t cap){(void)fd;(void)name;(void)cap;return 2;}
int main(void){
    ph[0]=(struct nvg_phdr){1,5,0,0,0,8192,8192,4096};
    ph[1]=(struct nvg_phdr){2,6,4096,4096,4096,16,16,8};
    assert(!nvg_link_register(1,"base.so","base.so"));
    assert(!nvg_link_image(1,(uintptr_t)base_image,sizeof base_image,ph,2));
    assert(!nvg_link_dynamic(1,(uintptr_t)base_image+4096));
    assert(!nvg_link_export(1,"base_value","",(uintptr_t)&base_value));
    assert(nvg_link_defer(2,"base.so","x.so",loader)==17);
    assert(!nvg_link_defer(2,"libopt.so.1.0","libopt.so.1",loader));
    assert(nvg_link_deferred_state(2)==1&&nvg_link_deferred_state(1)==0);
    assert(!nvg_link_enable_worker_scope());
    assert(!nvg_link_freeze());
    assert(nvg_link_defer(3,"y.so","y.so",loader)==16);
    /* ordinary modules still refuse late registration */
    assert(nvg_link_export(1,"late","",(uintptr_t)&late_value)==22);
    assert(!nvg_dlsym(NULL,"late_value"));
    assert(calls==0);   /* nothing loads before the first dlopen */
    pthread_t t[4];void *h[4];
    for(int i=0;i<4;i++)assert(!pthread_create(&t[i],NULL,racer,NULL));
    for(int i=0;i<4;i++){assert(!pthread_join(t[i],&h[i]));assert(h[i]==h[0]);}
    assert(calls==1&&reentered&&seen_handle==h[0]&&nvg_link_deferred_state(2)==2);
    assert(nvg_dlsym(h[0],"late_value")==&late_value);
    assert(nvg_dlsym(NULL,"late_value")==&late_value&&nvg_dlsym(NULL,"base_value")==&base_value);
    int k=0;nvg_dl_iterate_phdr(cb,&k);assert(k==1);
    struct nvg_dl_info di;assert(nvg_dladdr(image+16,&di)&&!strcmp(di.fname,"libopt.so.1.0"));
    struct nvg_dl_info d2;void *lm=NULL;assert(nvg_dladdr1(image+16,&d2,&lm,2)&&lm);
    struct nvg_link_map *m=lm;assert(m->prev&&!m->next&&m->prev->next==m);
    /* Stage 149: a published real path is what dladdr and the link_map report; names and dlopen rules stay */
    nvg_link_reset();calls=0;reentered=0;with_path=1;
    assert(!nvg_link_register(1,"base.so","base.so"));
    assert(!nvg_link_image(1,(uintptr_t)base_image,sizeof base_image,ph,2));
    assert(!nvg_link_dynamic(1,(uintptr_t)base_image+4096));
    assert(!nvg_link_defer(2,"libopt.so.1.0","libopt.so.1",loader));
    assert(nvg_link_late_path(2,"/drv/libopt.so.1.0")==22);   /* before freeze */
    assert(!nvg_link_freeze());
    assert(nvg_link_late_path(2,"/drv/libopt.so.1.0")==22);   /* pending but not being loaded: no image yet */
    void *hp=nvg_dlopen("libopt.so.1",2);assert(hp&&calls==1);
    assert(nvg_dladdr(image+16,&di)&&!strcmp(di.fname,"/drv dir/t\xc3\xadtulo/libopt.so.1.0"));
    assert(nvg_dladdr1(image+16,&d2,&lm,2)&&!strcmp(((struct nvg_link_map*)lm)->name,"/drv dir/t\xc3\xadtulo/libopt.so.1.0"));
    k=0;nvg_dl_iterate_phdr(cb,&k);assert(k==1);   /* dl_iterate_phdr name unchanged */
    assert(!nvg_dlopen("/drv dir/t\xc3\xadtulo/libopt.so.1.0",2));   /* absolute names stay refused */
    assert(nvg_dlopen("libopt.so.1.0",2)==hp);
    with_path=0;
    /* a refused load stays refused, the loader is not retried */
    nvg_link_reset();calls=0;refuse=1;
    assert(!nvg_link_register(1,"base.so","base.so"));
    assert(!nvg_link_defer(2,"libopt.so.1.0","libopt.so.1",loader));
    assert(!nvg_link_freeze());
    assert(!nvg_dlopen("libopt.so.1",2));assert(strstr(nvg_dlerror(),"refused"));
    assert(!nvg_dlopen("libopt.so.1",2));assert(calls==1&&nvg_link_deferred_state(2)==3);
    /* Stage 149: a native module (host functions, no ELF image) */
    nvg_link_reset();calls=0;refuse=0;
    assert(!nvg_link_register(1,"base.so","base.so"));
    assert(!nvg_link_image(1,(uintptr_t)base_image,sizeof base_image,ph,2));
    assert(!nvg_link_dynamic(1,(uintptr_t)base_image+4096));
    assert(!nvg_link_defer(37,"libnvg-nvml.so.1","libnvidia-ml.so.1",native_loader));
    assert(nvg_link_publish_native(37)==22);   /* before freeze */
    assert(!nvg_link_freeze());
    assert(!nvg_dlsym(NULL,"nvmlInit_v2"));
    void *n=nvg_dlopen("libnvidia-ml.so.1",2);assert(n&&calls==1&&nvg_link_deferred_state(37)==2);
    assert(nvg_dlsym(n,"nvmlInit_v2")==(void*)native_fn&&!nvg_dlsym(n,"nvmlDeviceGetPowerUsage"));
    k=0;nvg_dl_iterate_phdr(cb,&k);assert(k==0);
    assert(!nvg_dladdr((void*)native_fn,&di));
    assert(!nvg_dlclose(n));
    /* Stage 149: dlopen("/proc/self/fd/N") goes through the host content resolver, nothing else */
    nvg_link_reset();calls=0;refuse=0;
    assert(!nvg_link_register(1,"base.so","base.so"));
    assert(!nvg_link_image(1,(uintptr_t)base_image,sizeof base_image,ph,2));
    assert(!nvg_link_dynamic(1,(uintptr_t)base_image+4096));
    assert(!nvg_link_defer(37,"libnvg-nvml.so.1","libnvidia-ml.so.1",native_loader));
    assert(!nvg_dlopen("/proc/self/fd/47",1));   /* no resolver */
    assert(!nvg_link_fd_resolver(fd_resolver_fixture));
    assert(nvg_link_fd_resolver(other_resolver)==16);
    assert(nvg_dlopen("/proc/self/fd/47",1)==NULL);   /* not frozen yet */
    assert(!nvg_link_freeze());
    assert(nvg_link_fd_resolver(fd_resolver_fixture)==16);   /* after freeze */
    const char *bad[]={"/proc/self/fd/","/proc/self/fd/047","/proc/self/fd/4x","/proc/self/fd/1234567890","/proc/self/fd/-1","/proc/1/fd/47"};
    for(unsigned b=0;b<sizeof bad/sizeof *bad;b++)assert(!nvg_dlopen(bad[b],1));
    assert(!nvg_dlopen("/proc/self/fd/48",1)&&strstr(nvg_dlerror(),"registered module"));   /* content of no module */
    assert(!nvg_dlopen("/proc/self/fd/49",1));   /* resolver names a path, refused */
    n=nvg_dlopen("/proc/self/fd/47",1);assert(n&&calls==1&&nvg_link_deferred_state(37)==2&&resolved==3);
    assert(nvg_dlopen("libnvidia-ml.so.1",2)==n&&calls==1);
    assert(!nvg_dlclose(n)&&!nvg_dlclose(n));
    puts("LINK_DEFER PASS");return 0;
}
