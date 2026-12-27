// DERIVED from kext/gen/iofam2_25G342_fields.h (KDK DWARF + iofam_fields_asm.py on 25G342). Not generated from a 24H241 KDK.
// SPDX-License-Identifier: GPL-3.0-only
// macOS 24H241 (15.8.3) runs the same IOAcceleratorFamily2 487.4.4 as 25G342: interop/iofam2-24H241.json, read from this
// build's own kernel collections (iofam_contract.py), has the same classes, slots, supers, private slots and class sizes
// as interop/iofam2-25G342.json; the fields headers of 24G517 (family 485) and 25G342 are equal row for row. The rows
// below are 25G342's with the build renamed. Regenerate from a 24H241 KDK (kdk_fetch.sh) when one is published.
#pragma once
#define NVGA_IOFAM_FIELDS_BUILD "24H241"

// X(class, DWARF size, MetaClass size or 0 without a MetaClass): kdk_contract.py checks that they agree.
#define NVGA_IOFAM_ROOT_SIZES(X) \
    X(OSMetaClassBase, 0x8, 0) \
    X(OSObject, 0x10, 0x10) \
    X(IORegistryEntry, 0x28, 0x28) \
    X(IOService, 0x88, 0x88) \
    X(IOUserClient, 0xd8, 0xd8) \
    X(IOAccelerator, 0x88, 0x88)

// X(class, member, byte offset, bit offset (-1 unless a bit-field), bit size (0 unless a bit-field), access, type)
// for every data member each root declares itself (inherited ones are in their own class's rows), in order.
#define NVGA_IOFAM_FIELD_ROWS(X) \
    X(OSMetaClassBase, _vptr_OSMetaClassBase, 0x0, -1, 0, private, "int (**)()") \
    X(OSObject, retainCount, 0x8, -1, 0, private, "int") \
    X(IORegistryEntry, reserved, 0x10, -1, 0, protected, "IORegistryEntry::ExpansionData *") \
    X(IORegistryEntry, fRegistryTable, 0x18, -1, 0, private, "OSDictionary *") \
    X(IORegistryEntry, fPropertyTable, 0x20, -1, 0, private, "OSDictionary *") \
    X(IOService, reserved, 0x28, -1, 0, public, "IOService::ExpansionData *") \
    X(IOService, __provider, 0x30, -1, 0, private, "IOService *") \
    X(IOService, __providerGeneration, 0x38, -1, 0, private, "SInt32") \
    X(IOService, __resv1, 0x3c, -1, 0, private, "uint32_t") \
    X(IOService, __owner, 0x40, -1, 0, private, "IOService *") \
    X(IOService, __state, 0x48, -1, 0, private, "IOOptionBits[2]") \
    X(IOService, __timeBusy, 0x50, -1, 0, private, "uint64_t") \
    X(IOService, __accumBusy, 0x58, -1, 0, private, "uint64_t") \
    X(IOService, pwrMgt, 0x60, -1, 0, private, "IOServicePM *") \
    X(IOService, initialized, 0x68, -1, 0, protected, "bool") \
    X(IOService, __machPortHoldDestroy, 0x69, -1, 0, protected, "bool") \
    X(IOService, __resv2, 0x6a, -1, 0, protected, "uint8_t[6]") \
    X(IOService, pm_vars, 0x70, -1, 0, public, "void *") \
    X(IOService, _numInterruptSources, 0x78, -1, 0, public, "int") \
    X(IOService, _interruptSources, 0x80, -1, 0, public, "IOInterruptSource *") \
    X(IOUserClient, reserved, 0x88, -1, 0, public, "IOUserClient::ExpansionData *") \
    X(IOUserClient, __opaque_start, 0x90, -1, 0, public, "UInt8[0]") \
    X(IOUserClient, mappings, 0x90, -1, 0, public, "OSSet *") \
    X(IOUserClient, sharedInstance, 0x98, -1, 0, public, "UInt8") \
    X(IOUserClient, closed, 0x99, -1, 0, public, "UInt8") \
    X(IOUserClient, __ipcFinal, 0x9a, -1, 0, public, "UInt8") \
    X(IOUserClient, messageAppSuspended, 0x9b, 1240, 1, public, "UInt8") \
    X(IOUserClient, uc2022, 0x9b, 1241, 1, public, "UInt8") \
    X(IOUserClient, defaultLocking, 0x9b, 1242, 1, public, "UInt8") \
    X(IOUserClient, defaultLockingSingleThreadExternalMethod, 0x9b, 1243, 1, public, "UInt8") \
    X(IOUserClient, defaultLockingSetProperties, 0x9b, 1244, 1, public, "UInt8") \
    X(IOUserClient, opened, 0x9b, 1245, 1, public, "UInt8") \
    X(IOUserClient, __reservedA, 0x9b, 1246, 2, public, "UInt8") \
    X(IOUserClient, __ipc, 0x9c, -1, 0, public, "volatile SInt32") \
    X(IOUserClient, owners, 0xa0, -1, 0, public, "queue_head_t") \
    X(IOUserClient, lock, 0xb0, -1, 0, public, "IORWLock") \
    X(IOUserClient, filterLock, 0xc0, -1, 0, public, "IOLock") \
    X(IOUserClient, __reserved, 0xd0, -1, 0, public, "void *[1]") \
    X(IOUserClient, __opaque_end, 0xd8, -1, 0, public, "UInt8[0]")

#define NVGA_IOFAM_OFF_OSObject_retainCount 0x8
#define NVGA_IOFAM_OFF_IORegistryEntry_reserved 0x10
#define NVGA_IOFAM_OFF_IORegistryEntry_fRegistryTable 0x18
#define NVGA_IOFAM_OFF_IORegistryEntry_fPropertyTable 0x20
#define NVGA_IOFAM_OFF_IOService_reserved 0x28
#define NVGA_IOFAM_OFF_IOService___provider 0x30
#define NVGA_IOFAM_OFF_IOService___providerGeneration 0x38
#define NVGA_IOFAM_OFF_IOService___resv1 0x3c
#define NVGA_IOFAM_OFF_IOService___owner 0x40
#define NVGA_IOFAM_OFF_IOService___state 0x48
#define NVGA_IOFAM_OFF_IOService___timeBusy 0x50
#define NVGA_IOFAM_OFF_IOService___accumBusy 0x58
#define NVGA_IOFAM_OFF_IOService_pwrMgt 0x60
#define NVGA_IOFAM_OFF_IOService_initialized 0x68
#define NVGA_IOFAM_OFF_IOService___machPortHoldDestroy 0x69
#define NVGA_IOFAM_OFF_IOService___resv2 0x6a
#define NVGA_IOFAM_OFF_IOService_pm_vars 0x70
#define NVGA_IOFAM_OFF_IOService__numInterruptSources 0x78
#define NVGA_IOFAM_OFF_IOService__interruptSources 0x80
#define NVGA_IOFAM_OFF_IOUserClient_reserved 0x88
#define NVGA_IOFAM_OFF_IOUserClient___opaque_start 0x90
#define NVGA_IOFAM_OFF_IOUserClient_mappings 0x90
#define NVGA_IOFAM_OFF_IOUserClient_sharedInstance 0x98
#define NVGA_IOFAM_OFF_IOUserClient_closed 0x99
#define NVGA_IOFAM_OFF_IOUserClient___ipcFinal 0x9a
#define NVGA_IOFAM_OFF_IOUserClient___ipc 0x9c
#define NVGA_IOFAM_OFF_IOUserClient_owners 0xa0
#define NVGA_IOFAM_OFF_IOUserClient_lock 0xb0
#define NVGA_IOFAM_OFF_IOUserClient_filterLock 0xc0
#define NVGA_IOFAM_OFF_IOUserClient___reserved 0xd0
#define NVGA_IOFAM_OFF_IOUserClient___opaque_end 0xd8

// IOAcceleratorFamily2: data members recovered from its code by tools/iofam_fields_asm.py (llvm-objdump of the
// KDK's binary, sha256 da76e6bc76f9a6b7...). Each one is used the same way by at least two of its methods; the
// table's family_fields lists them, function and address. Names are NVGA's: there is no DWARF for them.
// X(class, member, byte offset, byte size, element count (1 unless an array), class size, element type)
#define NVGA_IOFAM_FAMILY_FIELD_ROWS(X) \
    X(IOAccelDisplayMachine, framebuffer_count, 0x108, 0x4, 1, 0x178, "uint32_t") \
    X(IOAccelDisplayMachine, display_pipes, 0x88, 0x80, 16, 0x178, "IOAccelDisplayPipe *") \
    X(IOAccelDisplayPipe, framebuffer, 0x98, 0x8, 1, 0x318, "IOFramebuffer *")

#define NVGA_IOFAM_DM_FB_COUNT_OFF 0x108   // IOAccelDisplayMachine::framebuffer_count
#define NVGA_IOFAM_DM_PIPES_OFF 0x88   // IOAccelDisplayMachine::display_pipes
#define NVGA_IOFAM_DM_PIPES_N 16
#define NVGA_IOFAM_PIPE_FB_OFF 0x98   // IOAccelDisplayPipe::framebuffer
