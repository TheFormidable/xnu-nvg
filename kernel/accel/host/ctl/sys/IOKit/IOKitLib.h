/* SPDX-License-Identifier: GPL-3.0-only
 * Host test only: the part of IOKit nvga_ctl uses (host/ctl), and native/uvm_fd.c (its tests/test_uvm_door.c plays the
 * kernel itself). Here services, user clients and the registry are the fake machine of fake_mac.c, whose NVGAccelerator
 * calls the real NVGA core (src/nvga_core.c). */
#ifndef NVGA_FAKE_IOKIT_H
#define NVGA_FAKE_IOKIT_H
#include <stdint.h>
#include <sys/types.h>
#include <CoreFoundation/CoreFoundation.h>
typedef int kern_return_t;
typedef int IOReturn;
typedef uint32_t mach_port_t, io_object_t, io_service_t, io_connect_t, io_registry_entry_t, io_iterator_t, task_port_t;
typedef char io_name_t[128];
#define KERN_SUCCESS 0
#define KERN_FAILURE 5
#define kIOReturnSuccess 0
#define kIOReturnError ((IOReturn) 0xe00002bc)
#define kIOReturnNoMemory ((IOReturn) 0xe00002bd)
#define kIOReturnBadArgument ((IOReturn) 0xe00002c2)
#define kIOReturnUnsupported ((IOReturn) 0xe00002c7)
#define kIOReturnNotPrivileged ((IOReturn) 0xe00002c1)
#define kIOReturnNotOpen ((IOReturn) 0xe00002cd)
#define kIOReturnBusy ((IOReturn) 0xe00002d5)
#define kIOReturnNotAttached ((IOReturn) 0xe00002d9)
#define kIOReturnNotPermitted ((IOReturn) 0xe00002e2)
#define kIOMainPortDefault ((mach_port_t) 0)
#define MACH_PORT_NULL ((mach_port_t) 0)
#define IO_OBJECT_NULL ((io_object_t) 0)
#define kIOServicePlane "IOService"
mach_port_t mach_task_self(void);
CFMutableDictionaryRef IOServiceMatching(const char *cls);
io_service_t IOServiceGetMatchingService(mach_port_t m, CFDictionaryRef match);
kern_return_t IOServiceGetMatchingServices(mach_port_t m, CFDictionaryRef match, io_iterator_t *it);
io_object_t IOIteratorNext(io_iterator_t it);
kern_return_t IOObjectRelease(io_object_t o);
kern_return_t IOServiceOpen(io_service_t s, task_port_t task, uint32_t type, io_connect_t *c);
kern_return_t IOServiceClose(io_connect_t c);
kern_return_t IOConnectCallScalarMethod(io_connect_t c, uint32_t sel, const uint64_t *in, uint32_t nin, uint64_t *out,
                                        uint32_t *nout);
kern_return_t IOConnectCallStructMethod(io_connect_t c, uint32_t sel, const void *in, size_t nin, void *out,
                                        size_t *nout);
CFTypeRef IORegistryEntryCreateCFProperty(io_registry_entry_t e, CFStringRef key, CFAllocatorRef a, uint32_t opts);
kern_return_t IORegistryEntrySetCFProperty(io_registry_entry_t e, CFStringRef key, CFTypeRef v);
kern_return_t IORegistryEntryGetParentEntry(io_registry_entry_t e, const char *plane, io_registry_entry_t *parent);
/* root as the fake machine says (NVGA_FAKE=noroot): flip asks geteuid() itself */
uid_t nvga_fake_geteuid(void);
#define geteuid nvga_fake_geteuid
#endif
