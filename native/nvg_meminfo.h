/* /proc/meminfo text for the guest (macOS host): the host's real figures in the Linux format. Used by stdio_bridge.c
 * (fopen) and guest_fd.c (open64 + read: eglcore 0x97f4a0); see stdio_bridge.c for why NVIDIA's driver needs it.
 * static: each runtime file that serves the path has its own copy, so every test links without the other file. */
#ifndef NVG_MEMINFO_H
#define NVG_MEMINFO_H
#ifdef __APPLE__
#include <sys/sysctl.h>
#include <mach/mach.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
static int nvg_meminfo_text(char *out,size_t cap){
    uint64_t mem=0;size_t n=sizeof mem;
    if(sysctlbyname("hw.memsize",&mem,&n,NULL,0)||!mem)return -1;
    vm_statistics64_data_t vm;mach_msg_type_number_t cnt=HOST_VM_INFO64_COUNT;
    mach_port_t host=mach_host_self();
    kern_return_t kr=host_statistics64(host,HOST_VM_INFO64,(host_info64_t)&vm,&cnt);
    mach_port_deallocate(mach_task_self(),host);
    if(kr!=KERN_SUCCESS)return -1;
    const uint64_t page=(uint64_t)vm_kernel_page_size;
    uint64_t fr=(uint64_t)vm.free_count*page,av=((uint64_t)vm.free_count+vm.inactive_count+vm.purgeable_count)*page;
    if(av>mem)av=mem;
    if(fr>av)fr=av;
    struct xsw_usage sw;memset(&sw,0,sizeof sw);n=sizeof sw;
    (void)sysctlbyname("vm.swapusage",&sw,&n,NULL,0);
    int w=snprintf(out,cap,"MemTotal:       %llu kB\nMemFree:        %llu kB\nMemAvailable:   %llu kB\nSwapTotal:      %llu kB\nSwapFree:       %llu kB\n",
        (unsigned long long)(mem>>10),(unsigned long long)(fr>>10),(unsigned long long)(av>>10),
        (unsigned long long)(sw.xsu_total>>10),(unsigned long long)(sw.xsu_avail>>10));
    return w<0||(size_t)w>=cap?-1:w;
}
#endif
#endif
