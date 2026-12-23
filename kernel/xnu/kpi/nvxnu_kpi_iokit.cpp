/*
 * XNU layer for NVIDIA's RM (K0e), D-K17: the parts of nvxnu_kpi.h that need IOKit's C++ classes (PCI devices,
 * the platform's model, the matched device's resources and interrupts). Includes Kernel.framework only, never an NVIDIA header. Compiles only on the Mac:
 *   xcrun clang++ -arch x86_64 -mkernel -std=gnu++17 -fno-rtti -fno-exceptions -fapple-kext -I kernel/xnu/include ...
 */
#include <IOKit/IOLib.h>
#include <IOKit/IOLocks.h>
#include <IOKit/IOService.h>
#include <IOKit/IOPlatformExpert.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IODMACommand.h>
#include "nvxnu_dma_fill.h"
#include <IOKit/IOWorkLoop.h>
#include <IOKit/IOInterruptEventSource.h>
#include <IOKit/pci/IOPCIDevice.h>
#include <IOKit/acpi/IOACPIPlatformDevice.h>
#include <libkern/c++/OSData.h>
#include <libkern/c++/OSIterator.h>

extern "C" {
#include "nvxnu_kpi.h"
}

/* The SDK marks the in-kernel IOPCIDevice "deprecated: use PCIDriverKit". PCIDriverKit is for user-space drivers; a
 * kernel extension that owns a GPU has only this class, so the warning is silenced for this file alone. */
#pragma clang diagnostic ignored "-Wdeprecated-declarations"

/* Every IOPCIDevice handed to the RM stays retained until nvxnu_kpi_pci_release_all (kext stop): the RM keeps the
 * handle for the life of the device and never says when it is done with it. */
#define NVXNU_PCI_MAX 32
static IOPCIDevice *pci_held[NVXNU_PCI_MAX];
static IOLock *pci_lock;

static IOLock *pci_table_lock(void)
{
    if (pci_lock == NULL) {
        IOLock *l = IOLockAlloc();
        if (l != NULL && !OSCompareAndSwapPtr(NULL, l, (void * volatile *)&pci_lock))
            IOLockFree(l);
    }
    return pci_lock;
}

/* macOS on x86 has one PCI segment; the domain must be 0. */
extern "C" void *nvxnu_kpi_pci_find(unsigned int domain, unsigned int bus, unsigned int slot, unsigned int function,
                                    unsigned short *vendor, unsigned short *device)
{
    IOPCIDevice *found = NULL;
    OSIterator *it;
    IOLock *l = pci_table_lock();
    OSObject *o;
    int i, free_slot = -1;

    if (domain != 0 || l == NULL)
        return NULL;
    it = IOService::getMatchingServices(IOService::serviceMatching("IOPCIDevice"));
    if (it == NULL)
        return NULL;
    while ((o = it->getNextObject()) != NULL) {
        IOPCIDevice *d = OSDynamicCast(IOPCIDevice, o);
        if (d != NULL && d->getBusNumber() == bus && d->getDeviceNumber() == slot &&
            d->getFunctionNumber() == function) {
            found = d;
            break;
        }
    }
    if (found == NULL) {
        it->release();
        return NULL;
    }
    IOLockLock(l);
    for (i = 0; i < NVXNU_PCI_MAX; i++) {
        if (pci_held[i] == found)
            break;
        if (pci_held[i] == NULL && free_slot < 0)
            free_slot = i;
    }
    if (i == NVXNU_PCI_MAX) {
        if (free_slot < 0) {
            IOLockUnlock(l);
            it->release();
            return NULL;
        }
        found->retain();
        pci_held[free_slot] = found;
    }
    IOLockUnlock(l);
    it->release();  /* the table's retain keeps the device */
    *vendor = found->configRead16(kIOPCIConfigVendorID);
    *device = found->configRead16(kIOPCIConfigDeviceID);
    return found;
}

/* The whole 4 KiB of PCIe configuration space goes through the extended accessors. */
extern "C" int nvxnu_kpi_pci_cfg_read(void *dev, unsigned int offset, unsigned int size, unsigned int *value)
{
    IOPCIDevice *d = (IOPCIDevice *)dev;

    if (d == NULL || offset + size > 0x1000 || (offset & (size - 1)) != 0)
        return -1;
    switch (size) {
    case 1: *value = d->extendedConfigRead8(offset); return 0;
    case 2: *value = d->extendedConfigRead16(offset); return 0;
    case 4: *value = d->extendedConfigRead32(offset); return 0;
    default: return -1;
    }
}

extern "C" int nvxnu_kpi_pci_cfg_write(void *dev, unsigned int offset, unsigned int size, unsigned int value)
{
    IOPCIDevice *d = (IOPCIDevice *)dev;

    if (d == NULL || offset + size > 0x1000 || (offset & (size - 1)) != 0)
        return -1;
    switch (size) {
    case 1: d->extendedConfigWrite8(offset, (UInt8)value); return 0;
    case 2: d->extendedConfigWrite16(offset, (UInt16)value); return 0;
    case 4: d->extendedConfigWrite32(offset, (UInt32)value); return 0;
    default: return -1;
    }
}

extern "C" void nvxnu_kpi_pci_release_all(void)
{
    IOLock *l = pci_lock;
    int i;

    if (l == NULL)
        return;
    IOLockLock(l);
    for (i = 0; i < NVXNU_PCI_MAX; i++) {
        if (pci_held[i] != NULL)
            pci_held[i]->release();
        pci_held[i] = NULL;
    }
    IOLockUnlock(l);
}

/* A notebook is a machine whose model the platform reports as a "...Book..." (MacBook, MacBookPro, MacBookAir). On a
 * Hackintosh this is the SMBIOS model OpenCore sets. */
extern "C" int nvxnu_kpi_is_notebook(void)
{
    IORegistryEntry *root = IORegistryEntry::getRegistryRoot();
    IORegistryEntry *platform;
    OSData *model;
    int r = 0;

    if (root == NULL)
        return 0;
    platform = root->getChildEntry(gIOServicePlane);  /* IOPlatformExpertDevice */
    if (platform == NULL)
        return 0;
    model = OSDynamicCast(OSData, platform->getProperty("model"));
    if (model != NULL) {
        const char *p = (const char *)model->getBytesNoCopy();
        unsigned int n = model->getLength(), i;
        for (i = 0; i + 4 <= n; i++) {
            if (p[i] == 'B' && p[i + 1] == 'o' && p[i + 2] == 'o' && p[i + 3] == 'k') {
                r = 1;
                break;
            }
        }
    }
    return r;
}

/* The boot console: IOPlatformExpert::getConsoleInfo, the KPI form of the platform's video information (on x86, the
 * EFI GOP framebuffer the booter handed over; PE_current_console itself is not exported to third-party kexts). */
extern "C" int nvxnu_kpi_boot_console(unsigned long long *phys, unsigned int *width, unsigned int *height,
                                      unsigned int *depth, unsigned int *pitch)
{
    IOPlatformExpert *pe = IOService::getPlatform();
    PE_Video v;

    if (pe == NULL)
        return 0;
    bzero(&v, sizeof(v));
    if (pe->getConsoleInfo(&v) != kIOReturnSuccess || v.v_baseAddr == 0 || v.v_width == 0)
        return 0;
    /* On x86 v_baseAddr is the physical address from the boot arguments (to verify on the Mac, K1). */
    *phys = (unsigned long long)v.v_baseAddr;
    *width = (unsigned int)v.v_width;
    *height = (unsigned int)v.v_height;
    *depth = (unsigned int)v.v_depth;
    *pitch = (unsigned int)v.v_rowBytes;
    return 1;
}

/* D-K34/D-K36: the kernel console after a BAR1 move, chosen by xnvgcons:
 *   1 (default) silence it, as the reference driver's NVRM does after placing BAR1 (setConsoleInfo(NULL, kPEDisableScreen),
 *     "silenced until the framebuffer takes over"): nothing draws through BAR1 while the RM and the GSP bring the
 *     card up. The seventh K1 boot, which moved the console into the new BAR1 instead (mode 2), reset the machine
 *     with no panic right after the move (D-K36).
 *   2 move it into the new BAR1 (kPEBaseAddressChange: initialize_screen maps the new physical base; bit 0 of
 *     v_baseAddr says it is physical, the flag bits are kept).
 *   0 leave it alone: it keeps writing to the old address, which nothing decodes any more (the sixth boot).
 * The platform's console information keeps the old address in modes 0 and 1; nv_get_screen_info translates it. */
extern "C" int nvxnu_kpi_console_rebase(unsigned long long old_base, unsigned long long old_size,
                                        unsigned long long new_base)
{
    IOPlatformExpert *pe = IOService::getPlatform();
    PE_Video v;
    unsigned long long phys;
    int mode = 1;

    if (pe == NULL)
        return 0;
    (void)PE_parse_boot_argn("xnvgcons", &mode, sizeof(mode));
    if (mode != 1 && mode != 2)
        return 0;
    bzero(&v, sizeof(v));
    if (pe->getConsoleInfo(&v) != kIOReturnSuccess || v.v_baseAddr == 0 || v.v_width == 0)
        return 0;
    phys = (unsigned long long)v.v_baseAddr & ~3ull;
    if (phys < old_base || phys - old_base >= old_size)
        return 0;
    if (mode == 1)
        return pe->setConsoleInfo(NULL, kPEDisableScreen) == kIOReturnSuccess ? 2 : -1;
    v.v_baseAddr = (unsigned long)(new_base + (phys - old_base)) | (v.v_baseAddr & 3ul);
    return pe->setConsoleInfo(&v, kPEBaseAddressChange) == kIOReturnSuccess ? 1 : -1;
}

/* D-K41 (K1 24H241, 2026-12-10): the console was silenced only after the move, so for the whole move (decoding off, BAR1
 * resized and moved, the bridge window changed) a verbose boot's other threads kept writing to the old BAR1 and reading
 * it to scroll; a read that nothing decodes can reset the platform. Five of eight boots of that day hung or reset
 * ("went to Windows") right where the console stops, with nothing on disk. The console is silenced before the move. */
extern "C" int nvxnu_kpi_console_quiet(unsigned long long base, unsigned long long size, int quiet)
{
    IOPlatformExpert *pe = IOService::getPlatform();
    PE_Video v;
    unsigned long long phys;
    int mode = 1;

    if (pe == NULL)
        return 0;
    (void)PE_parse_boot_argn("xnvgcons", &mode, sizeof(mode));
    if (mode != 1)
        return 0;
    bzero(&v, sizeof(v));
    if (pe->getConsoleInfo(&v) != kIOReturnSuccess || v.v_baseAddr == 0 || v.v_width == 0)
        return 0;
    phys = (unsigned long long)v.v_baseAddr & ~3ull;
    if (phys < base || phys - base >= size)
        return 0;
    if (pe->setConsoleInfo(NULL, quiet ? kPEDisableScreen : kPEEnableScreen) != kIOReturnSuccess)
        return -1;
    return quiet ? 2 : 1;
}

/* --- memory for the GPU ------------------------------------------------------------------------------------- */

static IOOptionBits nvxnu_map_cache(int cache)
{
    switch (cache) {
    case NVXNU_CACHE_UC: return kIOMapInhibitCache;
    case NVXNU_CACHE_WC: return kIOMapWriteCombineCache;
    default:             return kIOMapDefaultCache;
    }
}

/* IOBufferMemoryDescriptor: wired, mapped in the kernel with the cache mode in its options. The physical mask also
 * carries the alignment: its low clear bits. */
/* Zero-filled: IOBufferMemoryDescriptor zeroes every wired buffer it makes, before initWithOptions gives the memory
 * entry its cache mode (xnu IOBufferMemoryDescriptor::initWithPhysicalMask: IOKernelAllocateWithPhysicalRestrict and
 * kernel_memory_allocate with KMA_ZERO, iopa_alloc then bzero, IOMalloc with Z_ZERO). The zeroes are written through
 * the write-back mapping, and the pmap flushes a page's lines when it turns it uncached or write-combined. Zeroing
 * again through *kva would write through that mapping: one bus write per byte when uncached (rep stos takes no fast
 * path on UC memory), ~0.4 ms per 4 KiB page on the K1 13th boot (k1alloc sysuc_*). D-K40. */
extern "C" void *nvxnu_kpi_mem_alloc(unsigned long long size, unsigned long long align, int contiguous,
                                     unsigned long long phys_mask, int cache, void **kva)
{
    IOOptionBits opts = kIODirectionInOut | nvxnu_map_cache(cache);
    IOBufferMemoryDescriptor *bmd;
    mach_vm_address_t mask;

    if (align < PAGE_SIZE)
        align = PAGE_SIZE;
    if ((align & (align - 1)) != 0)
        return NULL;
    mask = (mach_vm_address_t)(phys_mask & ~(align - 1));
    if (contiguous)
        opts |= kIOMemoryPhysicallyContiguous;
    bmd = IOBufferMemoryDescriptor::inTaskWithPhysicalMask(kernel_task, opts, size, mask);
    if (bmd == NULL)
        return NULL;
    *kva = bmd->getBytesNoCopy();
    if (*kva == NULL) {
        bmd->release();
        return NULL;
    }
    return bmd;
}

extern "C" void nvxnu_kpi_mem_free(void *mem)
{
    ((IOBufferMemoryDescriptor *)mem)->release();
}

/* getPhysicalSegment walks the page list to the end of the physically contiguous run at offset on every call, so
 * the caller asks once per run (per page, a contiguous run of n pages costs n^2/2 steps). */
extern "C" int nvxnu_kpi_mem_phys_run(void *mem, unsigned long long offset, unsigned long long *phys,
                                      unsigned long long *run)
{
    IOBufferMemoryDescriptor *bmd = (IOBufferMemoryDescriptor *)mem;
    IOByteCount len = 0;
    addr64_t pa;

    if (offset >= bmd->getLength())
        return -1;
    pa = bmd->getPhysicalSegment(offset, &len, kIOMemoryMapperNone);
    if (pa == 0 || len == 0)
        return -1;
    *phys = pa;
    *run = len;
    return 0;
}

extern "C" int nvxnu_kpi_mem_phys(void *mem, unsigned long long offset, unsigned long long *phys)
{
    unsigned long long run;
    return nvxnu_kpi_mem_phys_run(mem, offset, phys, &run);
}

/* --- kernel mappings of physical pages ----------------------------------------------------------------------- */

struct nvxnu_kmap {
    IOMemoryDescriptor *md;
    IOMemoryMap        *map;
    void               *copy;       /* D-K28: a private copy of a range at physical 0 instead of md and map */
    unsigned long long  copy_size;
};

/* osfmk's physical reads through the kernel's own physical map (com.apple.kpi.unsupported, declared). */
extern "C" unsigned int ml_phys_read_byte_64(addr64_t paddr64);

#define NVXNU_PHYS0_COPY_MAX (64u * 1024u)

static IOMemoryDescriptor *nvxnu_phys_descriptor(const unsigned long long *phys, unsigned long long count,
                                                 int contiguous_hint)
{
    IOAddressRange *r;
    IOMemoryDescriptor *md;
    unsigned long long i, n = 0;

    if (count == 0)
        return NULL;
    r = (IOAddressRange *)IOMalloc(count * sizeof(*r));
    if (r == NULL)
        return NULL;
    for (i = 0; i < count; i++) {
        unsigned long long pa = contiguous_hint ? phys[0] + i * PAGE_SIZE : phys[i];
        if (n != 0 && r[n - 1].address + r[n - 1].length == pa)
            r[n - 1].length += PAGE_SIZE;  /* coalesce physically consecutive pages */
        else {
            r[n].address = pa;
            r[n].length = PAGE_SIZE;
            n++;
        }
    }
    md = IOMemoryDescriptor::withAddressRanges(r, (UInt32)n, kIODirectionInOut | kIOMemoryTypePhysical64, TASK_NULL);
    IOFree(r, count * sizeof(*r));
    return md;
}

/* cuc9/cuc11 (2026-12-12, 2026-12-15): nvidia-uvm's push end (channel spinlock held) wrote its 2 MiB-page pushbuffer
 * through a kernel mapping and took a not-present write fault at a page boundary (hypothesis, not yet seen on the GPU:
 * this mapping, a device pager filled lazily, with the fault taken where XNU cannot resolve it).
 * Linux's vmap enters every PTE before returning. A physical descriptor maps through a device pager; enter each page
 * now, where a fault may sleep: a read, and on write-back RAM an atomic add of 0 (a write that changes nothing, even
 * against a concurrent GPU write), so the PTE is writable before any locked writer reaches it. */
static void nvxnu_kmap_enter(mach_vm_address_t va, mach_vm_size_t len, int cache)
{
    for (mach_vm_size_t off = 0; off < len; off += PAGE_SIZE) {
        volatile UInt32 *w = (volatile UInt32 *)(uintptr_t)(va + off);
        if (cache == NVXNU_CACHE_WB)
            (void)__atomic_fetch_add((UInt32 *)(uintptr_t)w, 0u, __ATOMIC_RELAXED);
        else
            (void)*w;
    }
}

static void *nvxnu_map_descriptor_opts(IOMemoryDescriptor *md, int cache, void **map, int ram)
{
    struct nvxnu_kmap *k;

    if (md == NULL)
        return NULL;
    k = (struct nvxnu_kmap *)IOMalloc(sizeof(*k));
    if (k == NULL) {
        md->release();
        return NULL;
    }
    bzero(k, sizeof(*k));
    k->md = md;
    k->map = md->createMappingInTask(kernel_task, 0, kIOMapAnywhere | nvxnu_map_cache(cache));
    if (k->map == NULL) {
        md->release();
        IOFree(k, sizeof(*k));
        return NULL;
    }
    if (ram)   /* RAM only: never touch MMIO (BAR registers can have read side effects) */
        nvxnu_kmap_enter(k->map->getVirtualAddress(), k->map->getLength(), cache);
    *map = k;
    return (void *)k->map->getVirtualAddress();
}

static void *nvxnu_map_descriptor(IOMemoryDescriptor *md, int cache, void **map)
{
    return nvxnu_map_descriptor_opts(md, cache, map, 0);
}

extern "C" void *nvxnu_kpi_map_pages(const unsigned long long *phys, unsigned int count, int cache, void **map)
{
    return nvxnu_map_descriptor(nvxnu_phys_descriptor(phys, count, 0), cache, map);
}

/* RAM pages only (the layer's own, a process's wired pages, nvidia-uvm's chunks): every PTE entered before return. */
extern "C" void *nvxnu_kpi_map_ram_pages(const unsigned long long *phys, unsigned int count, int cache, void **map)
{
    return nvxnu_map_descriptor_opts(nvxnu_phys_descriptor(phys, count, 0), cache, map, 1);
}

extern "C" void *nvxnu_kpi_map_user_pages_fixed(unsigned long long addr, const unsigned long long *phys,
                                               unsigned int count, int cache, void **map)
{
    IOMemoryDescriptor *md = nvxnu_phys_descriptor(phys, count, 0);
    struct nvxnu_kmap *k;

    if (md == NULL || addr == 0 || (addr & PAGE_MASK) != 0) {
        if (md != NULL)
            md->release();
        return NULL;
    }
    k = (struct nvxnu_kmap *)IOMalloc(sizeof(*k));
    if (k == NULL) {
        md->release();
        return NULL;
    }
    bzero(k, sizeof(*k));
    k->md = md;
    /* in the kernel API a mapping is at the given address unless kIOMapAnywhere is set */
    k->map = md->createMappingInTask(current_task(), (mach_vm_address_t)addr, nvxnu_map_cache(cache));
    if (k->map == NULL || k->map->getAddress() != (mach_vm_address_t)addr) {
        if (k->map != NULL)
            k->map->release();
        md->release();
        IOFree(k, sizeof(*k));
        return NULL;
    }
    *map = k;
    return (void *)(uintptr_t)addr;
}

/* nvidia-uvm's managed memory (nvxnu_kpi.h): single pages over a range the process keeps reserved.
 *
 * Mapping: kIOMapOverwrite enters the page at exactly addr in place of what is there (IOKit maps with fixed+overwrite
 * and, for such a mapping, never deallocates the address range when the IOMemoryMap goes: the range is the caller's).
 * Unmapping: one vm_map of anonymous memory with no access, fixed+overwrite, replaces the page's entry, so the address
 * is never free and never readable in between; then the IOMemoryMap is dropped, and the reservation is entered once
 * more in case that release touched the range. If the task's map refuses (the task is going away), the range is
 * deallocated instead: a hole in a dying task rather than a page left mapped.
 * osfmk's calls below are in com.apple.kpi.unsupported (and task_reference/task_deallocate in com.apple.kpi.mach). */
extern "C" {
kern_return_t vm_map(vm_map_t target_map, vm_offset_t *address, vm_size_t size, vm_offset_t mask, int flags,
                     ipc_port_t port, vm_offset_t offset, boolean_t copy, vm_prot_t cur_protection,
                     vm_prot_t max_protection, vm_inherit_t inheritance);
kern_return_t vm_deallocate(vm_map_t map, vm_offset_t start, vm_size_t size);
vm_map_t get_task_map(task_t task);
}

extern "C" void *nvxnu_kpi_user_space_get(void)
{
    task_t t = current_task();

    if (t == NULL || t == kernel_task)
        return NULL;
    task_reference(t);
    return t;
}

extern "C" void nvxnu_kpi_user_space_put(void *space)
{
    if (space != NULL)
        task_deallocate((task_t)space);
}

extern "C" void *nvxnu_kpi_user_page_map(void *space, unsigned long long addr, unsigned long long phys, int writable)
{
    IOMemoryDescriptor *md;
    IOMemoryMap *m;

    if (space == NULL || addr == 0 || (addr & PAGE_MASK) != 0)
        return NULL;
    md = nvxnu_phys_descriptor(&phys, 1, 0);
    if (md == NULL)
        return NULL;
    m = md->createMappingInTask((task_t)space, (mach_vm_address_t)addr,
                                kIOMapOverwrite | nvxnu_map_cache(NVXNU_CACHE_WB) | (writable ? 0 : kIOMapReadOnly));
    md->release();   /* the mapping holds its descriptor */
    if (m != NULL && m->getAddress() != (mach_vm_address_t)addr) {
        m->release();
        m = NULL;
    }
    return m;
}

static kern_return_t nvxnu_user_reserve(vm_map_t map, unsigned long long addr)
{
    vm_offset_t a = (vm_offset_t)addr;

    return vm_map(map, &a, PAGE_SIZE, 0, VM_FLAGS_FIXED | VM_FLAGS_OVERWRITE, IPC_PORT_NULL, 0, FALSE, VM_PROT_NONE,
                  VM_PROT_READ | VM_PROT_WRITE, VM_INHERIT_NONE);
}

extern "C" void nvxnu_kpi_user_page_unmap(void *space, unsigned long long addr, void *page)
{
    vm_map_t map = space != NULL ? get_task_map((task_t)space) : NULL;
    kern_return_t kr = map != NULL ? nvxnu_user_reserve(map, addr) : KERN_INVALID_ARGUMENT;

    if (page != NULL)
        ((IOMemoryMap *)page)->release();
    if (map == NULL)
        return;
    if (kr == KERN_SUCCESS)
        kr = nvxnu_user_reserve(map, addr);
    if (kr != KERN_SUCCESS) {
        static int said;

        (void)vm_deallocate(map, (vm_offset_t)addr, PAGE_SIZE);
        if (OSIncrementAtomic(&said) < 8)
            IOLog("NVRM-xnu: user page at 0x%llx could not be turned back into a reservation (0x%x); deallocated\n", addr, kr);
    }
}

/* K1 (D-K28), third K1 boot: IOKit cannot describe physical address 0 (getPhysicalSegment takes address 0 for "no
 * segment"), so a cached mapping of the BIOS data area, which x86emu asks for on the primary VGA GPU, always failed.
 * Linux hands out its direct map there. A kext has no direct map; the range at 0, cached and small, is given as a
 * private copy read through the kernel's physical map. x86emu reads the real BIOS data; what it writes stays in the
 * copy (on Linux it would reach RAM, which nothing in macOS reads back as BIOS data). */
static void *nvxnu_map_phys0_copy(unsigned long long size, void **map)
{
    struct nvxnu_kmap *k;
    unsigned char *buf;
    unsigned long long i;

    if (size == 0 || size > NVXNU_PHYS0_COPY_MAX)
        return NULL;
    k = (struct nvxnu_kmap *)IOMalloc(sizeof(*k));
    if (k == NULL)
        return NULL;
    bzero(k, sizeof(*k));
    buf = (unsigned char *)IOMalloc((vm_size_t)size);
    if (buf == NULL) {
        IOFree(k, sizeof(*k));
        return NULL;
    }
    for (i = 0; i < size; i++)
        buf[i] = (unsigned char)ml_phys_read_byte_64((addr64_t)i);
    k->copy = buf;
    k->copy_size = size;
    *map = k;
    return buf;
}

extern "C" void *nvxnu_kpi_map_range(unsigned long long phys, unsigned long long size, int cache, void **map)
{
    if (phys == 0 && cache == NVXNU_CACHE_WB)
        return nvxnu_map_phys0_copy(size, map);
    IOMemoryDescriptor *md = IOMemoryDescriptor::withAddressRange(phys, size,
                                                                  kIODirectionInOut | kIOMemoryTypePhysical64,
                                                                  TASK_NULL);
    return nvxnu_map_descriptor(md, cache, map);
}

extern "C" void nvxnu_kpi_unmap(void *map)
{
    struct nvxnu_kmap *k = (struct nvxnu_kmap *)map;

    if (k->copy != NULL) {
        IOFree(k->copy, (vm_size_t)k->copy_size);
        IOFree(k, sizeof(*k));
        return;
    }
    k->map->release();
    k->md->release();
    IOFree(k, sizeof(*k));
}

/* --- R5: physical ranges mapped into a task ------------------------------------------------------------------ */

extern "C" void *nvxnu_kpi_map_user(void *task, const unsigned long long *pairs, unsigned int count, int cache,
                                    int read_only, unsigned long long *uaddr)
{
    IOAddressRange *r;
    IOMemoryDescriptor *md;
    struct nvxnu_kmap *k;
    unsigned int i;

    if (task == NULL || count == 0)
        return NULL;
    r = (IOAddressRange *)IOMalloc(count * sizeof(*r));
    if (r == NULL)
        return NULL;
    for (i = 0; i < count; i++) {
        r[i].address = pairs[2 * i];
        r[i].length = pairs[2 * i + 1];
    }
    md = IOMemoryDescriptor::withAddressRanges(r, count, kIODirectionInOut | kIOMemoryTypePhysical64, TASK_NULL);
    IOFree(r, count * sizeof(*r));
    if (md == NULL)
        return NULL;
    k = (struct nvxnu_kmap *)IOMalloc(sizeof(*k));
    if (k == NULL) {
        md->release();
        return NULL;
    }
    bzero(k, sizeof(*k));
    k->md = md;
    k->map = md->createMappingInTask((task_t)task, 0,
                                     kIOMapAnywhere | nvxnu_map_cache(cache) | (read_only ? kIOMapReadOnly : 0));
    if (k->map == NULL) {
        md->release();
        IOFree(k, sizeof(*k));
        return NULL;
    }
    *uaddr = k->map->getAddress();
    return k;
}

/* The allocation's own buffer (wired, prepared at creation) mapped into the task. A physical descriptor goes through
 * a device pager that IOKit fills one page at a time when it maps (populateDevicePager), and that the task then faults
 * a page at a time: K1 boot 12 measured ~2.8 us per 4 KiB page, ~11 ms for a 16 MiB host-visible buffer. Mapping the
 * buffer maps its VM object, and kIOMapPrefault enters its pages from the buffer's page list in one pass. Linux maps
 * the same pages (nvidia_mmap_sysmem, vm_insert_page). The mapping holds the buffer until it is unmapped. */
extern "C" void *nvxnu_kpi_map_user_mem(void *task, void *mem, unsigned long long offset, unsigned long long length,
                                        int cache, int read_only, unsigned long long *uaddr)
{
    IOBufferMemoryDescriptor *bmd = (IOBufferMemoryDescriptor *)mem;
    struct nvxnu_kmap *k;

    if (task == NULL || bmd == NULL || length == 0 || (offset & PAGE_MASK) != 0 || (length & PAGE_MASK) != 0 ||
        offset > bmd->getLength() || length > bmd->getLength() - offset)
        return NULL;
    k = (struct nvxnu_kmap *)IOMalloc(sizeof(*k));
    if (k == NULL)
        return NULL;
    bzero(k, sizeof(*k));
    bmd->retain();
    k->md = bmd;
    k->map = bmd->createMappingInTask((task_t)task, 0,
                                      kIOMapAnywhere | kIOMapPrefault | nvxnu_map_cache(cache) |
                                          (read_only ? kIOMapReadOnly : 0),
                                      offset, length);
    if (k->map == NULL) {
        bmd->release();
        IOFree(k, sizeof(*k));
        return NULL;
    }
    *uaddr = k->map->getAddress();
    return k;
}

extern "C" void nvxnu_kpi_unmap_user(void *umap)
{
    struct nvxnu_kmap *k = (struct nvxnu_kmap *)umap;

    (void)k->map->unmap();  /* the process's range goes now, not when the last reference does */
    k->map->release();
    k->md->release();
    IOFree(k, sizeof(*k));
}

/* --- user pages: a descriptor over the calling task's range, prepared (wired) until unwired ----------------- */

extern "C" void *nvxnu_kpi_user_wire(unsigned long long uaddr, unsigned long long size, int write)
{
    IODirection dir = write ? kIODirectionInOut : kIODirectionOut;  /* Out: the device only reads the pages */
    unsigned long long start = uaddr & ~(unsigned long long)PAGE_MASK;
    unsigned long long len = ((uaddr + size + PAGE_MASK) & ~(unsigned long long)PAGE_MASK) - start;
    IOMemoryDescriptor *md = IOMemoryDescriptor::withAddressRange(start, len, dir, current_task());

    if (md == NULL)
        return NULL;
    if (md->prepare(dir) != kIOReturnSuccess) {  /* a page that is not mapped, or not writable when asked */
        md->release();
        return NULL;
    }
    return md;
}

extern "C" int nvxnu_kpi_user_page_phys(void *wired, unsigned long long index, unsigned long long *phys)
{
    IOMemoryDescriptor *md = (IOMemoryDescriptor *)wired;
    addr64_t pa;

    if (index * PAGE_SIZE >= md->getLength())
        return -1;
    pa = md->getPhysicalSegment(index * PAGE_SIZE, NULL, kIOMemoryMapperNone);
    if (pa == 0)
        return -1;
    *phys = pa;
    return 0;
}

extern "C" void nvxnu_kpi_user_unwire(void *wired)
{
    IOMemoryDescriptor *md = (IOMemoryDescriptor *)wired;

    md->complete(md->getDirection());  /* marks the pages dirty when the device could write them */
    md->release();
}

/* --- device DMA: IODMACommand with the system mapper (none on a machine without an IOMMU in use, where bus
 * addresses are CPU physical). One command per mapping, prepared until unmapped. ---------------------------- */

struct nvxnu_dma {
    IODMACommand       *cmd;
    IOMemoryDescriptor *md;
};

static int nvxnu_dma_seg(void *cmd, unsigned long long off, unsigned long long *addr, unsigned long long *len)
{
    UInt64 offset = off;
    UInt32 nseg = 1;
    IODMACommand::Segment64 seg;

    if (static_cast<IODMACommand *>(cmd)->gen64IOVMSegments(&offset, &seg, &nseg) != kIOReturnSuccess || nseg != 1)
        return -1;
    *addr = seg.fIOVMAddr;
    *len = seg.fLength;
    return 0;
}

extern "C" void *nvxnu_kpi_dma_map(void *os_device, const unsigned long long *phys, unsigned long long count,
                                   int contiguous, int read_only, unsigned long long *bus)
{
    struct nvxnu_dma *d;
    unsigned long long n = contiguous ? 1 : count;

    (void)os_device;  /* the system mapper serves every device on macOS x86 */
    (void)read_only;
    d = (struct nvxnu_dma *)IOMalloc(sizeof(*d));
    if (d == NULL)
        return NULL;
    d->md = nvxnu_phys_descriptor(phys, count, contiguous);
    d->cmd = IODMACommand::withSpecification(IODMACommand::OutputHost64, 64, 0, IODMACommand::kMapped, 0, 1);
    if (d->md == NULL || d->cmd == NULL || d->cmd->setMemoryDescriptor(d->md, true) != kIOReturnSuccess)
        goto fail;
    if (contiguous) {
        unsigned long long addr = 0, len = 0;
        if (nvxnu_dma_seg(d->cmd, 0, &addr, &len) || len < count * PAGE_SIZE)
            goto fail;  /* the mapper split a run the device needs contiguous */
        bus[0] = addr;
    } else if (nvxnu_dma_fill(nvxnu_dma_seg, d->cmd, n, PAGE_SIZE, bus)) {
        goto fail;
    }
    return d;
fail:
    if (d->cmd != NULL) {
        d->cmd->clearMemoryDescriptor();
        d->cmd->release();
    }
    if (d->md != NULL)
        d->md->release();
    IOFree(d, sizeof(*d));
    return NULL;
}

extern "C" void nvxnu_kpi_dma_unmap(void *dma)
{
    struct nvxnu_dma *d = (struct nvxnu_dma *)dma;

    d->cmd->clearMemoryDescriptor();
    d->cmd->release();
    d->md->release();
    IOFree(d, sizeof(*d));
}

/* --- K0f: the matched device ---------------------------------------------------------------------------------- */

/* PCI capability IDs (PCI Local Bus spec): MSI and MSI-X. */
#define NVXNU_PCI_CAP_MSI   0x05
#define NVXNU_PCI_CAP_MSIX  0x11

extern "C" int nvxnu_kpi_pci_info(void *os_device, struct nvxnu_pci_info *info)
{
    IOPCIDevice *d = (IOPCIDevice *)os_device;
    UInt8 cap_offset = 0;  /* this SDK's findPCICapability takes a UInt8 offset */
    unsigned int i, line;
    int upper_half = 0;

    if (d == NULL || info == NULL)
        return -1;
    bzero(info, sizeof(*info));
    info->domain = 0;  /* one PCI segment on x86 macOS */
    info->bus = d->getBusNumber();
    info->slot = d->getDeviceNumber();
    info->function = d->getFunctionNumber();
    info->vendor = d->configRead16(kIOPCIConfigVendorID);
    info->device = d->configRead16(kIOPCIConfigDeviceID);
    info->subsystem_vendor = d->configRead16(kIOPCIConfigSubSystemVendorID);
    info->subsystem_device = d->configRead16(kIOPCIConfigSubSystemID);
    info->class_code = d->configRead32(kIOPCIConfigRevisionID) >> 8;
    line = d->configRead8(kIOPCIConfigInterruptLine);
    info->irq_line = (line == 0xff) ? 0 : line;
    info->has_msi = d->findPCICapability(NVXNU_PCI_CAP_MSI, &cap_offset) != 0;
    cap_offset = 0;
    info->has_msix = d->findPCICapability(NVXNU_PCI_CAP_MSIX, &cap_offset) != 0;

    for (i = 0; i < 6; i++) {
        UInt8 reg = (UInt8)(kIOPCIConfigBaseAddress0 + 4 * i);
        UInt32 raw;
        IODeviceMemory *m;

        if (upper_half) {  /* the upper half of a 64-bit BAR: an empty slot, as Linux's pci_resource */
            upper_half = 0;
            continue;
        }
        raw = d->configRead32(reg);
        if (raw & 0x1) {
            info->bar[i].flags = NVXNU_BAR_IO;
        } else {
            if (((raw >> 1) & 0x3) == 0x2) {
                info->bar[i].flags |= NVXNU_BAR_64;
                upper_half = 1;
            }
            if (raw & 0x8)
                info->bar[i].flags |= NVXNU_BAR_PREFETCH;
        }
        m = d->getDeviceMemoryWithRegister(reg);  /* the range the platform assigned; NULL when none */
        if (m != NULL) {
            info->bar[i].phys = m->getPhysicalAddress();
            info->bar[i].size = m->getLength();
        }
    }
    return 0;
}

extern "C" int nvxnu_kpi_pci_enable(void *os_device)
{
    IOPCIDevice *d = (IOPCIDevice *)os_device;

    if (d == NULL)
        return -1;
    (void)d->setMemoryEnable(true);
    return 0;
}

extern "C" void nvxnu_kpi_pci_set_master(void *os_device, int on)
{
    IOPCIDevice *d = (IOPCIDevice *)os_device;

    if (d != NULL)
        (void)d->setBusMasterEnable(on != 0);
}

/*
 * Publishing the RM's device name as "model" follows the driver of reference:
 *   NullMoth NVIDIA driver for macOS
 *   Copyright (c) 2026 NullMoth Systems.
 *   SPDX-License-Identifier: GPL-3.0-only
 * The name comes from the RM's released-chip table; "Unknown..." (no entry) publishes nothing rather than a guess.
 */
extern "C" void nvxnu_kpi_pci_set_model(void *os_device, const char *nm)
{
    IOPCIDevice *d = (IOPCIDevice *)os_device;
    static const char u[] = "Unknown";
    unsigned int len = 0, i;

    if (d == NULL || nm == NULL || nm[0] == 0)
        return;
    for (i = 0; i < sizeof u - 1 && nm[i] == u[i]; i++) {}
    if (i == sizeof u - 1)
        return;
    while (nm[len])
        len++;
    d->setProperty("model", (void *)nm, len + 1);
}

/* PCI Express capability (PCIe base spec 7.5.3): Device Capabilities at +4 (bit 28 FLR capable), Device Control at
 * +8 (bit 15 Initiate FLR), Device Status at +0xa (bit 5 Transactions Pending). */
#define NVXNU_PCI_CAP_EXP          0x10
#define NVXNU_PCIE_DEVCAP_FLR      (1u << 28)
#define NVXNU_PCIE_DEVCTL_BCR_FLR  0x8000u
#define NVXNU_PCIE_DEVSTA_TRPND    0x0020u

extern "C" int nvxnu_kpi_pci_flr(void *os_device)
{
    IOPCIDevice *d = (IOPCIDevice *)os_device;
    UInt8 cap = 0;
    unsigned int waited;
    int rc = 0;

    if (d == NULL || d->findPCICapability(NVXNU_PCI_CAP_EXP, &cap) == 0 || cap == 0)
        return -1;
    if ((d->configRead32((UInt8)(cap + 4)) & NVXNU_PCIE_DEVCAP_FLR) == 0)
        return -1;
    (void)d->saveDeviceState();
    for (waited = 0; waited < 100 && (d->configRead16((UInt8)(cap + 0xa)) & NVXNU_PCIE_DEVSTA_TRPND); waited += 10)
        IOSleep(10);  /* as pci_wait_for_pending_transaction; Linux goes on after its wait too */
    d->configWrite16((UInt8)(cap + 8), (UInt16)(d->configRead16((UInt8)(cap + 8)) | NVXNU_PCIE_DEVCTL_BCR_FLR));
    IOSleep(100);  /* PCIe: no configuration request for 100 ms after an FLR */
    for (waited = 100; d->configRead16(kIOPCIConfigVendorID) == 0xffff; waited += 20) {
        if (waited >= 1000) {
            rc = -2;
            break;
        }
        IOSleep(20);
    }
    (void)d->restoreDeviceState();
    return rc;
}

/* D-K32: the GPU's IOPCIDevice is published by an IOPCI2PCIBridge whose own provider is the bridge's IOPCIDevice. */
extern "C" void *nvxnu_kpi_pci_upstream_bridge(void *os_device)
{
    IOPCIDevice *d = (IOPCIDevice *)os_device;
    IORegistryEntry *p;

    if (d == NULL || (p = d->getParentEntry(gIOServicePlane)) == NULL ||
        (p = p->getParentEntry(gIOServicePlane)) == NULL)
        return NULL;
    return OSDynamicCast(IOPCIDevice, p);
}

extern "C" void *nvxnu_kpi_pageable_alloc(unsigned long long size)
{
    return size == 0 || size > (1ull << 30) ? NULL : IOMallocPageable((vm_size_t)size, PAGE_SIZE);
}

extern "C" void nvxnu_kpi_pageable_free(void *p, unsigned long long size)
{
    if (p != NULL)
        IOFreePageable(p, (vm_size_t)size);
}

/* The ACPI node of the host bridge above the GPU (PCI0 under AppleACPIPCI): the first IOACPIPlatformDevice up the
 * service plane. Found by class name (metaCast with a string), so the kext imports nothing from IOACPIFamily and
 * the D-K44 trap (a metaclass the kernel does not export to kexts) cannot happen; the call is a virtual one. */
extern "C" int nvxnu_kpi_host_crs(void *os_device, unsigned char *buf, unsigned int cap)
{
    IOService *s = (IOService *)os_device;
    IOACPIPlatformDevice *acpi = NULL;
    OSObject *o = NULL;
    OSData *d;
    int len = -1;

    for (int i = 0; s != NULL && i < 16 && acpi == NULL; i++) {
        s = s->getProvider();
        if (s != NULL && s->metaCast("IOACPIPlatformDevice") != NULL)
            acpi = static_cast<IOACPIPlatformDevice *>(s);
    }
    if (acpi == NULL || buf == NULL || acpi->evaluateObject("_CRS", &o) != kIOReturnSuccess || o == NULL)
        return -1;
    d = OSDynamicCast(OSData, o);
    if (d != NULL && d->getLength() <= cap) {
        memcpy(buf, d->getBytesNoCopy(), d->getLength());
        len = (int)d->getLength();
    }
    o->release();
    return len;
}

extern "C" int nvxnu_kpi_pci_mem_in_use(void *os_device, unsigned long long base, unsigned long long size)
{
    OSDictionary *match = IOService::serviceMatching("IOPCIDevice");
    OSIterator *it;
    OSObject *o;
    int n = 0;

    if (match == NULL)
        return -1;
    it = IOService::getMatchingServices(match);
    match->release();
    if (it == NULL)
        return -1;
    while ((o = it->getNextObject()) != NULL) {
        IOPCIDevice *d = OSDynamicCast(IOPCIDevice, o);
        unsigned int i, count;

        if (d == NULL || d == (IOPCIDevice *)os_device)
            continue;
        count = d->getDeviceMemoryCount();
        for (i = 0; i < count; i++) {
            IODeviceMemory *m = d->getDeviceMemoryWithIndex(i);
            unsigned long long p, l;

            if (m == NULL)
                continue;
            p = m->getPhysicalAddress();
            l = m->getLength();
            if (l != 0 && p < base + size && base < p + l)
                n++;
        }
    }
    it->release();
    return n;
}

/* D-K35: IOPCIFamily tags each IODeviceMemory with its BAR register (getDeviceMemoryWithRegister matches tag & 0xff);
 * the list is the device's IODeviceMemory property, replaced whole with setDeviceMemory.
 * D-K44 (K1 24H241, 2026-12-10 panic: page fault in this function, CR2 = RAX = the GOT entry's value): the kernel
 * of 24H241 exports no IODeviceMemory::metaClass to kexts (kmutil libraries lists the symbol neither resolved nor
 * unresolved), so OSDynamicCast(IODeviceMemory, ...) read through a pointer the boot linker made up: mapped or not
 * by chance of the KASLR slide, which is why the early hangs came and went. The class is asked by name instead. The
 * list is taken with copyProperty, retained, as IOPCIFamily may replace it while it configures the bus. */
extern "C" int nvxnu_kpi_pci_bar_range_set(void *os_device, unsigned int reg, unsigned long long phys,
                                           unsigned long long size)
{
    IOPCIDevice *d = (IOPCIDevice *)os_device;
    OSArray *old, *arr;
    IODeviceMemory *m;
    IOOptionBits tag = reg;
    unsigned int i, n;
    int found = 0, on = 1;

    if (d == NULL || size == 0)
        return -1;
    if (PE_parse_boot_argn("xnvgdevmem", &on, sizeof(on)) && on == 0)  /* bisection switch (seventh K1 boot) */
        return 0;
    {
        OSObject *p = d->copyProperty("IODeviceMemory");
        old = p != NULL ? OSDynamicCast(OSArray, p) : NULL;
        if (p != NULL && old == NULL)
            p->release();
    }
    n = (old != NULL) ? old->getCount() : 0;
    arr = OSArray::withCapacity(n + 1);
    if (arr == NULL) {
        if (old != NULL)
            old->release();
        return -1;
    }
    for (i = 0; i < n; i++) {
        OSObject *o = old->getObject(i);
        IODeviceMemory *e = (o != NULL && o->metaCast("IODeviceMemory") != NULL) ? (IODeviceMemory *)o : NULL;

        if (e != NULL && !found && (e->getTag() & 0xffu) == reg) {
            tag = e->getTag();
            found = 1;
            continue;
        }
        if (o != NULL)
            arr->setObject(o);
    }
    if (old != NULL)
        old->release();
    m = IODeviceMemory::withRange((IOPhysicalAddress)phys, (IOPhysicalLength)size);
    if (m == NULL) {
        arr->release();
        return -1;
    }
    m->setTag(tag);
    arr->setObject(m);
    m->release();
    d->setDeviceMemory(arr);
    arr->release();
    return found;
}

/* D-K13: each interrupt gets a work loop of its own, and its handler runs there, a kernel thread, with the source
 * masked while it runs (IOInterruptEventSource). */
struct nvxnu_irq {
    IOWorkLoop             *wl;
    IOInterruptEventSource *src;
    void                  (*handler)(void *arg);
    void                   *arg;
};

static void irq_action(OSObject *owner, IOInterruptEventSource *sender, int count)
{
    struct nvxnu_irq *q = (struct nvxnu_irq *)sender->getRefcon();

    (void)owner;
    (void)count;  /* one call serves every interrupt that arrived while the source was masked, as Linux's level IRQ */
    if (q != NULL)
        q->handler(q->arg);
}

/* An empty action: IOWorkLoop::runAction holds the gate while it runs, and handlers run under the same gate
 * (closeGate/openGate are protected in this SDK). */
static IOReturn irq_sync(OSObject *target, void *a0, void *a1, void *a2, void *a3)
{
    (void)target; (void)a0; (void)a1; (void)a2; (void)a3;
    return kIOReturnSuccess;
}

/* The provider's interrupt specifiers: the first MSI one when wanted, else the first line interrupt. */
static int irq_index(IOPCIDevice *d, int want_msi, int *is_msi)
{
    int idx, type, line = -1;

    for (idx = 0; d->getInterruptType(idx, &type) == kIOReturnSuccess; idx++) {
        if (type & kIOInterruptTypePCIMessaged) {
            if (want_msi) {
                *is_msi = 1;
                return idx;
            }
        } else if (line < 0) {
            line = idx;
        }
    }
    *is_msi = 0;
    return line;
}

extern "C" void *nvxnu_kpi_irq_attach(void *os_device, int want_msi, void (*handler)(void *arg), void *arg,
                                      int *is_msi)
{
    IOPCIDevice *d = (IOPCIDevice *)os_device;
    struct nvxnu_irq *q;
    int idx;

    if (d == NULL || handler == NULL || is_msi == NULL)
        return NULL;
    idx = irq_index(d, want_msi, is_msi);
    if (idx < 0)
        return NULL;
    q = (struct nvxnu_irq *)IOMalloc(sizeof(*q));
    if (q == NULL)
        return NULL;
    bzero(q, sizeof(*q));
    q->handler = handler;
    q->arg = arg;
    q->wl = IOWorkLoop::workLoop();
    if (q->wl != NULL)
        q->src = IOInterruptEventSource::interruptEventSource(d, irq_action, d, idx);
    if (q->src == NULL) {
        if (q->wl != NULL)
            q->wl->release();
        IOFree(q, sizeof(*q));
        return NULL;
    }
    q->src->setRefcon(q);
    q->src->disable();  /* attached disabled; enable follows once the bottom half's queue exists */
    if (q->wl->addEventSource(q->src) != kIOReturnSuccess) {
        q->src->release();
        q->wl->release();
        IOFree(q, sizeof(*q));
        return NULL;
    }
    return q;
}

/* Runs the handler once on the interrupt's work loop, under its gate (never beside a running handler): an interrupt
 * the handler set aside while the RM's object tables were being changed (nvxnu_isr_fence_*, nvxnu_device.c). */
static IOReturn irq_kick_action(OSObject *target, void *a0, void *a1, void *a2, void *a3)
{
    struct nvxnu_irq *q = (struct nvxnu_irq *)a0;

    (void)target; (void)a1; (void)a2; (void)a3;
    if (q != NULL && q->src->isEnabled())   /* not once nvxnu_kpi_irq_disable has run */
        q->handler(q->arg);
    return kIOReturnSuccess;
}

extern "C" void nvxnu_kpi_irq_kick(void *irq)
{
    struct nvxnu_irq *q = (struct nvxnu_irq *)irq;

    if (q != NULL && q->wl != NULL)
        (void)q->wl->runAction(irq_kick_action, q->src, q);
}

extern "C" void nvxnu_kpi_irq_enable(void *irq)
{
    struct nvxnu_irq *q = (struct nvxnu_irq *)irq;

    if (q != NULL)
        q->src->enable();
}

extern "C" void nvxnu_kpi_irq_disable(void *irq)
{
    struct nvxnu_irq *q = (struct nvxnu_irq *)irq;

    if (q == NULL)
        return;
    q->src->disable();
    (void)q->wl->runAction(irq_sync, q->src);  /* runs with the work loop's gate: no handler is running then */
}

extern "C" void nvxnu_kpi_irq_detach(void *irq)
{
    struct nvxnu_irq *q = (struct nvxnu_irq *)irq;

    if (q == NULL)
        return;
    q->wl->removeEventSource(q->src);
    q->src->release();
    q->wl->release();
    IOFree(q, sizeof(*q));
}
