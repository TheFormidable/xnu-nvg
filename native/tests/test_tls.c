#include "../tls_runtime.h"
#include <pthread.h>
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <errno.h>
static const struct nvg_tls_index first={1,0}, tail={1,32}, other={2,0};
static pthread_mutex_t gate=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv=PTHREAD_COND_INITIALIZER;
static int ready;
static void *worker(void *arg) {
    int value=*(int*)arg;
    unsigned char *p=nvg_tls_get_addr(&first),*q=nvg_tls_get_addr(&tail),*r=nvg_tls_get_addr(&other);
    assert(p&&q&&r&&p[0]==7&&p[1]==8&&*q==0&&*r==3);
    assert(((uintptr_t)p%64)==0&&q==p+32&&p!=r);
    p[0]=(unsigned char)value;*r=(unsigned char)value;
    assert(!pthread_mutex_lock(&gate));
    ready++;assert(!pthread_cond_broadcast(&cv));
    while(ready<2)assert(!pthread_cond_wait(&cv,&gate));
    assert(!pthread_mutex_unlock(&gate));
    assert(*(unsigned char*)nvg_tls_get_addr(&first)==value&&*r==value);
    return NULL;
}
static void *late_worker(void *arg){
    const struct nvg_tls_index late={33,0};
    unsigned char *p=nvg_tls_get_addr(&late);
    assert(p&&p[0]==5&&p[1]==6);p[0]=(unsigned char)*(int*)arg;
    return NULL;
}
int main(void){
    unsigned char a[]={7,8},b[]={3};
    assert(nvg_tls_get_addr(&first)==NULL);
    assert(nvg_tls_register(0,a,2,64,64)==EINVAL);
    assert(nvg_tls_register(1,a,2,64,3)==EINVAL);
    assert(!nvg_tls_register(1,a,2,64,64));assert(!nvg_tls_register(2,b,1,8,8));
    a[0]=99;b[0]=99;
    assert(nvg_tls_register(1,a,2,64,64)==EBUSY);
    assert(!nvg_tls_freeze());assert(!nvg_tls_freeze());
    assert(nvg_tls_register(3,a,2,64,64)==EBUSY);
    const struct nvg_tls_index bad={1,64},missing={3,0};
    assert(!nvg_tls_get_addr(&bad)&&!nvg_tls_get_addr(&missing));
    pthread_t t[2];int v[]={11,22};
    for(int i=0;i<2;i++)assert(!pthread_create(&t[i],NULL,worker,&v[i]));
    for(int i=0;i<2;i++)assert(!pthread_join(t[i],NULL));
    assert(*(unsigned char*)nvg_tls_get_addr(&first)==7);
    assert(*(unsigned char*)nvg_tls_get_addr(&other)==3);
    /* late template: refused before the freeze was tested above by EBUSY on id 3; an existing
     * thread (this one) sees it on first access, a taken id stays refused */
    unsigned char c[]={5,6,7};const struct nvg_tls_index late={33,0},late_tail={33,15};
    assert(nvg_tls_register_late(1,c,3,16,8)==EBUSY);
    assert(nvg_tls_register_late(33,c,3,16,3)==EINVAL);
    assert(!nvg_tls_get_addr(&late));
    assert(!nvg_tls_register_late(33,c,3,16,8));c[0]=99;
    assert(nvg_tls_register_late(33,c,3,16,8)==EBUSY);
    unsigned char *l=nvg_tls_get_addr(&late);assert(l&&l[0]==5&&l[2]==7&&!*(unsigned char*)nvg_tls_get_addr(&late_tail));
    l[0]=1;
    pthread_t lt;int lv=44;
    assert(!pthread_create(&lt,NULL,late_worker,&lv));assert(!pthread_join(lt,NULL));
    assert(l[0]==1&&nvg_tls_get_addr(&late)==l);
    puts("TLS_RUNTIME_FIXTURE PASS: templates, alignment, zero fill, bounds, independent threads, late templates");
}
