/* Explicit standalone hardware probe; only NVRM type 0 and selector 7. */
#include "vfd.h"
#include <IOKit/IOKitLib.h>
#include <mach/mach.h>
#include <inttypes.h>
#include <stdio.h>
#include <unistd.h>
struct state {unsigned opened,closed;};
static int op(void *p,uintptr_t *out){
    struct state *s=p;
    CFMutableDictionaryRef match=IOServiceMatching("NVRM");
    if(!match)return 12;
    io_iterator_t it=IO_OBJECT_NULL;
    kern_return_t kr=IOServiceGetMatchingServices(kIOMainPortDefault,match,&it);
    if(kr!=KERN_SUCCESS)return 19;
    io_service_t svc=IOIteratorNext(it),extra=IOIteratorNext(it);
    IOObjectRelease(it);
    if(extra)IOObjectRelease(extra);
    if(!svc||extra){if(svc)IOObjectRelease(svc);return 19;}
    io_connect_t conn=IO_OBJECT_NULL;
    kr=IOServiceOpen(svc,mach_task_self(),0,&conn);
    IOObjectRelease(svc);
    if(kr!=KERN_SUCCESS){fprintf(stderr,"NVRM open error=0x%x\n",(unsigned)kr);return 13;}
    *out=conn;s->opened++;return 0;
}
static int caps(void *p,uintptr_t cookie,uint64_t *out){
    (void)p;uint32_t count=1;
    kern_return_t kr=IOConnectCallScalarMethod((io_connect_t)cookie,7,NULL,0,out,&count);
    if(kr!=KERN_SUCCESS||count!=1){fprintf(stderr,"NVRM caps error=0x%x count=%u\n",(unsigned)kr,count);return 5;}
    return 0;
}
static void cl(void *p,uintptr_t cookie){
    struct state *s=p;
    kern_return_t kr=IOServiceClose((io_connect_t)cookie);
    if(kr==KERN_SUCCESS)s->closed++;
    else fprintf(stderr,"NVRM close error=0x%x\n",(unsigned)kr);
}
int main(void){
    if(geteuid()==0){fputs("Do not run as root.\n",stderr);return 2;}
    struct state s={0};struct nvg_vfd_ops ops={op,caps,cl};
    nvg_vfd a=0,b=0;uint64_t first=0,second=0;int rc=0;
    if((rc=nvg_vfd_init(&ops,&s)))goto done;
    if((rc=nvg_vfd_open("/dev/nvidiactl",2,&a)))goto done;
    if((rc=nvg_vfd_caps(a,&first)))goto done;
    if((rc=nvg_vfd_dup(a,&b)))goto done;
    if((rc=nvg_vfd_close(a)))goto done;
    a=0;
    if(s.closed){rc=5;goto done;}
    if((rc=nvg_vfd_caps(b,&second)))goto done;
    if(first!=second)rc=5;
done:
    if(a)nvg_vfd_close(a);
    if(b)nvg_vfd_close(b);
    if(nvg_vfd_shutdown())rc=5;
    if(s.opened!=1||s.closed!=1)rc=5;
    printf("NVRM_VFD_PROBE %s caps=0x%" PRIx64 " opened=%u closed=%u error=%d gpu_execution=false\n",
           rc?"REFUSED":"PASS",first,s.opened,s.closed,rc);
    return rc?2:0;
}
