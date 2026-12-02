#include <IOKit/IOKitLib.h>
#include <mach/mach.h>
#include <inttypes.h>
#include <stdio.h>
#include <unistd.h>
/* Only reviewed selector 7; no RM escapes or memory mapping. */
int main(void) {
    if (geteuid() == 0) { fputs("Do not run as root.\n", stderr); return 2; }
    io_iterator_t it = IO_OBJECT_NULL;
    CFMutableDictionaryRef match = IOServiceMatching("NVRM");
    if (!match) return 2;
    kern_return_t kr = IOServiceGetMatchingServices(kIOMainPortDefault, match, &it);
    if (kr != KERN_SUCCESS) return 2;
    unsigned found=0, passed=0;
    io_service_t svc;
    while ((svc=IOIteratorNext(it))) {
        ++found;
        uint64_t registry=0; IORegistryEntryGetRegistryEntryID(svc,&registry);
        io_connect_t conn=IO_OBJECT_NULL;
        kr=IOServiceOpen(svc,mach_task_self(),0,&conn);
        if (kr!=KERN_SUCCESS) { printf("registry=0x%" PRIx64 " open_error=0x%x\n",registry,(unsigned)kr); IOObjectRelease(svc); continue; }
        uint64_t caps=0; uint32_t count=1;
        kr=IOConnectCallScalarMethod(conn,7,NULL,0,&caps,&count);
        if (kr==KERN_SUCCESS && count==1) { printf("registry=0x%" PRIx64 " selector7_caps=0x%" PRIx64 "\n",registry,caps); ++passed; }
        else printf("registry=0x%" PRIx64 " caps_error=0x%x count=%u\n",registry,(unsigned)kr,count);
        IOServiceClose(conn); IOObjectRelease(svc);
    }
    IOObjectRelease(it);
    printf("NVRM_CONTROL_PROBE services=%u selector7_success=%u gpu_execution=false\n",found,passed);
    return passed ? 0 : 2;
}
