#include "../link_bridge.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <pthread.h>
static int value=42,other=17;
static int order[8],n;
static void record(void *p){order[n++]=*(int*)p;}
static void *worker(void *p){
    (void)p;assert(!nvg_dlerror());
    assert(!nvg_dlopen("absent.so",2));assert(nvg_dlerror());assert(!nvg_dlerror());
    return NULL;
}
int main(void){
    assert(!nvg_link_register(1,"fixture.so.1.2","fixture.so.1"));
    assert(nvg_link_register(2,"fixture.so.1","other.so")==17);
    assert(!nvg_link_register(2,"other.so","other.so"));
    assert(!nvg_link_export(1,"value","",(uintptr_t)&value));
    assert(!nvg_link_export(1,"value","TEST_1",(uintptr_t)&other));
    assert(nvg_link_export(1,"value","",(uintptr_t)&value)==17);
    assert(!nvg_link_export(2,"value","",(uintptr_t)&other));
    assert(!nvg_link_freeze());
    assert(nvg_link_register(3,"late.so","late.so")==16);
    void *h=nvg_dlopen("fixture.so.1",2);assert(h);
    assert(nvg_dlopen("fixture.so.1.2",5)==h);
    assert(nvg_dlsym(h,"value")==&value);
    assert(nvg_dlvsym(h,"value","TEST_1")==&other);
    assert(!nvg_dlvsym(h,"value","TEST_2"));assert(nvg_dlerror());assert(!nvg_dlerror());
    assert(!nvg_dlopen("/tmp/fixture.so.1",2));assert(nvg_dlerror());
    assert(!nvg_dlopen("fixture.so.1",0x102));assert(nvg_dlerror());
    void *b=nvg_dlopen("other.so",1);assert(b&&b!=h&&nvg_dlsym(b,"value")==&other);
    assert(!nvg_dlclose(b));
    assert(!nvg_dlclose(h)&&nvg_dlsym(h,"value")==&value);
    assert(!nvg_dlclose(h)&&!nvg_dlsym(h,"value"));
    pthread_t t;assert(!pthread_create(&t,NULL,worker,NULL));assert(!pthread_join(t,NULL));
    assert(nvg_dlerror());assert(!nvg_dlerror());
    nvg_link_reset();assert(!nvg_dlopen("fixture.so.1",2));assert(nvg_dlerror());
    assert(!nvg_link_register(1,"libpthread.so.0","libpthread.so.0"));
    assert(!nvg_link_register(2,"libc.so.6","libc.so.6"));
    assert(!nvg_link_export(1,"key","",(uintptr_t)&value));
    assert(!nvg_link_export(1,"key","GLIBC_2.2.5",(uintptr_t)&value));
    assert(!nvg_link_export(2,"key","",(uintptr_t)&value));
    assert(!nvg_link_export(1,"ambiguous","",(uintptr_t)&value));
    assert(!nvg_link_export(2,"ambiguous","",(uintptr_t)&other));
    assert(!nvg_link_enable_worker_scope());
    assert(!nvg_link_freeze());
    assert(nvg_link_enable_worker_scope()==16);
    h=nvg_dlopen("libpthread.so.0",0x101);assert(h);
    assert(nvg_dlsym(h,"key")==&value);
    assert(nvg_dlvsym(h,"key","GLIBC_2.2.5")==&value);
    assert(!nvg_dlvsym(h,"key","GLIBC_9.99")&&nvg_dlerror());
    b=nvg_dlopen(NULL,0x101);assert(b&&b!=h);
    assert(nvg_dlsym(b,"key")==&value&&nvg_dlsym(NULL,"key")==&value);
    assert(!nvg_dlsym(b,"ambiguous")&&nvg_dlerror());
    assert(!nvg_dlopen("libpthread.so.0",0x109)&&nvg_dlerror());
    assert(!nvg_dlopen("/usr/lib/libSystem.B.dylib",0x101)&&nvg_dlerror());
    assert(!nvg_dlclose(b)&&!nvg_dlsym(b,"key")&&nvg_dlerror());
    assert(!nvg_dlclose(h));nvg_link_reset();
    assert(!nvg_dlopen(NULL,0x101)&&nvg_dlerror());
    puts("ELF_WORKER_DYNAMIC_SCOPE_FIXTURE PASS: global and main handles, exact versions, ambiguous refusal and reset");
    int ids[4]={1,2,3,4},dso1,dso2;
    assert(!nvg___cxa_atexit(record,&ids[0],&dso1));
    assert(!nvg___cxa_atexit(record,&ids[1],&dso2));
    assert(!nvg___cxa_atexit(record,&ids[2],&dso1));
    nvg___cxa_finalize(&dso1);assert(n==2&&order[0]==3&&order[1]==1);
    nvg___cxa_finalize(&dso1);assert(n==2);
    assert(!nvg___cxa_atexit(record,&ids[3],&dso2));
    nvg___cxa_finalize(NULL);assert(n==4&&order[2]==4&&order[3]==2);
    nvg___cxa_finalize(NULL);assert(n==4);
    puts("ELF_LINK_FIXTURE PASS: namespace, SONAME, version lookup, reference counts, thread errors and C++ destructor order");
}
