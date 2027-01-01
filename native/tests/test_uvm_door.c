/* Which user client uvm_fd.c opens for /dev/nvidia-uvm: its IOKit half, with the kernel played here (the headers are the
 * stand-ins of kernel/accel/host/ctl/sys). XnuNvgUVM itself, as always; and NVGAccelerator's door to it (nvga_abi.h,
 * NVGA_UC_RMT_KIND(2)) only when macOS refuses that one, as it does to an app in the sandbox. */
#include "../uvm_fd.h"
#include <IOKit/IOKitLib.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
struct nvga_fake_cf {char s[32];long long n;};
enum {RM=1,UVM,ACC,ITER,DIRECT=10,DOOR};
static int accelerator,rm_given,direct_opens,door_opens,closes,bound_on,called_on;
static kern_return_t direct_answer,door_answer;
static uint32_t door_type;
CFStringRef nvga_fake_cfstr(const char *s){struct nvga_fake_cf *o=calloc(1,sizeof *o);snprintf(o->s,sizeof o->s,"%s",s);return o;}
CFStringRef CFStringCreateWithCString(CFAllocatorRef a,const char *s,CFStringEncoding e){(void)a;(void)e;return nvga_fake_cfstr(s);}
bool CFNumberGetValue(CFNumberRef n,CFNumberType t,void *v){(void)t;*(long long*)v=n->n;return true;}
CFTypeID CFGetTypeID(CFTypeRef o){(void)o;return 1;}
CFTypeID CFNumberGetTypeID(void){return 1;}
void CFRelease(CFTypeRef o){free((void*)o);}
mach_port_t mach_task_self(void){return 1;}
CFMutableDictionaryRef IOServiceMatching(const char *cls){return (CFMutableDictionaryRef)nvga_fake_cfstr(cls);}
static io_service_t service(CFDictionaryRef m){
    io_service_t s=!strcmp(m->s,"XnuNvgRM")?RM:!strcmp(m->s,"XnuNvgUVM")?UVM:!strcmp(m->s,"NVGAccelerator")&&accelerator?ACC:0;
    CFRelease(m);return s;   /* the real calls take the dictionary's reference */
}
io_service_t IOServiceGetMatchingService(mach_port_t p,CFDictionaryRef m){(void)p;return service(m);}
kern_return_t IOServiceGetMatchingServices(mach_port_t p,CFDictionaryRef m,io_iterator_t *it){(void)p;rm_given=service(m)!=RM;*it=ITER;return KERN_SUCCESS;}
io_object_t IOIteratorNext(io_iterator_t it){(void)it;return rm_given++?0:RM;}
kern_return_t IOObjectRelease(io_object_t o){(void)o;return KERN_SUCCESS;}
CFTypeRef IORegistryEntryCreateCFProperty(io_registry_entry_t e,CFStringRef key,CFAllocatorRef a,uint32_t o){
    (void)a;(void)o;assert(e==UVM);
    struct nvga_fake_cf *n=(struct nvga_fake_cf*)nvga_fake_cfstr("");n->n=!strcmp(key->s,"XnuNvgUVMABI")?2:1;return n;
}
kern_return_t IOServiceOpen(io_service_t s,task_port_t task,uint32_t type,io_connect_t *c){
    (void)task;
    if(s==UVM){direct_opens++;assert(type==0);if(!direct_answer)*c=DIRECT;return direct_answer;}
    assert(s==ACC);door_opens++;door_type=type;if(!door_answer)*c=DOOR;return door_answer;
}
kern_return_t IOServiceClose(io_connect_t c){assert(c==DIRECT||c==DOOR);closes++;return KERN_SUCCESS;}
kern_return_t IOConnectCallScalarMethod(io_connect_t c,uint32_t sel,const uint64_t *in,uint32_t nin,uint64_t *out,uint32_t *nout){
    (void)in;(void)nin;
    if(sel==0xFFFF0001u){bound_on=(int)c;return KERN_SUCCESS;}
    called_on=(int)c;if(out&&nout)*out=0;return KERN_SUCCESS;
}
/* one open of /dev/nvidia-uvm on a machine that answers so; its errno */
static int open_on(int acc,kern_return_t direct,kern_return_t door){
    uint32_t t=0;
    accelerator=acc;direct_answer=direct;door_answer=door;direct_opens=door_opens=closes=bound_on=called_on=0;door_type=0;
    int rc=nvg_uvm_open(2,&t);
    if(!rc){assert(!nvg_uvm_call(t,NVG_UVM_DEINITIALIZE,NULL)&&!nvg_uvm_close(t)&&closes==1);}
    assert(direct_opens==1);return rc;
}
int main(void){
    /* any program: the direct open, and the accelerator is not asked */
    assert(!open_on(1,KERN_SUCCESS,KERN_SUCCESS)&&!door_opens&&bound_on==DIRECT&&called_on==DIRECT);
    /* macOS says no: the same connection by the accelerator's door, and every call goes there */
    assert(!open_on(1,kIOReturnNotPermitted,KERN_SUCCESS)&&door_opens==1&&door_type==0x4e470102u&&bound_on==DOOR&&called_on==DOOR);
    assert(!open_on(1,kIOReturnNotPrivileged,KERN_SUCCESS)&&door_opens==1&&bound_on==DOOR);
    /* a kernel from before the door, and a Mac without the accelerator: EACCES, what Linux says of a device one may not open */
    assert(open_on(1,kIOReturnNotPermitted,kIOReturnBadArgument)==13&&door_opens==1&&!bound_on);
    assert(open_on(0,kIOReturnNotPermitted,KERN_SUCCESS)==13&&!door_opens);
    /* any other refusal is the kernel's own answer: the door would say the same */
    assert(open_on(1,kIOReturnNoMemory,KERN_SUCCESS)==12&&!door_opens);
    puts("test_uvm_door: PASS");return 0;
}
