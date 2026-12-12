# K1 boot 1: first boot with our own NVGRM (XnuNvgRM), 2026-12-04

Machine: Ryzen 5 5500 (no iGPU, PCIe Gen3 root ports), RTX 5050 10de:2d83 (GB207, ASUS 1043:8a3f) at 01:00.0,
macOS 26.7.3 25G342. OpenCore stick NVUVMEXP injects XnuNvgRM.kext into BootKernelExtensions.kc.
Kext: build5 (commit d7b953d), executable sha256 63b45152398027ea808e1d9f4fc7aa2a8e0162a9a4826804ec3c9876c5e7bd67,
UUID C05284C0-4DA5-3F41-9D9D-D13D145C6B9B (loaded UUID matched).
Boot-args (stick profile k1-amfioff-withkextlog): `... -v keepsyms=1 debug=0x100 -nvoff -nmdrmoff xnvg=1 xnvgcrumb=1
amfi_get_out_of_my_way=1 amfi=0x80 kextlog=0x7E` (full line in opencore.txt). -nvoff keeps the reference driver's NVRM off; the
reference driver's NVRMFB still publishes the firmware framebuffer (NVRMBootFB).

All times UTC (the Mac's log is UTC-05:00: 03:45 local = 08:45Z).

## Timeline

| UTC | Event |
|---|---|
| 08:43:05 | OpenCore log starts (boot.efi lines only; OC's injection lines are not logged at DisplayLevel 0x80000002) |
| 08:43:37 | kernel boot time |
| 08:43:49 | IOPCIFamily: console relocated to 0x840000000 (BAR1 + 0 of the 5050) |
| 08:43:52 | XnuNvgRM loaded, module start returns ("is now started"); `NVRM: loading NVIDIA open RM, XNU layer`; crumb "4 probe-ok" (t=16235 ms). Stubs hit at load: os_is_vgx_hyper, os_is_nvswitch_present (Linux: same answers) |
| 08:43:52 | reference NVRMFB: "driver off - firmware framebuffer 1920x1080 rowbytes 8192 in BAR1 lights the screen"; NVRMBootFB published |
| 08:43:56 | XnuNvgRM published on the GPU's IOPCIDevice (xnvg-state "ready", level 1). Desktop reached normally |
| 08:45:32-33 | Ladder L1 (no GPU open): PASS. RM 620.70.06, card-info 10de:2d83 at 0:01:00.0 gpu_id 0x100, BAR0 0xf8000000/64 MiB, BAR1 0x840000000/64 MiB, root client 0xc1d00001, probed 0x100 |
| 08:45:56-57 | Ladder L2 (first GPU open, rm_init_adapter, 1.1 s): FAIL kIOReturnUnsupported. GSP-RM booted, then RmInitX86Emu failed (address 0). Screen froze, no pointer |
| 08:49 | Screen freeze checked: WindowServer and the system alive (remote session kept working) |
| 08:51-08:56 | Exploration blocks A (PCI), B (log), C (RMT ABI robustness), D (NV0000 controls), F/G/H (display and accelerator data) |
| 08:57:22-25 | Block E: GPU open x3: each fails "unexpected WPR2 already up" (0.26 s each), clean |
| 09:02:32 | Block G2: 68 read-only NV0000 controls, all clean |
| 09:12 | ioreg / PCI / GOP data of this package captured |

## Rungs

- **Boot / kext start: PASS.** First boot that reaches the desktop with XnuNvgRM injected. Tries 1-6 hung because
  NVIDIA's gcc_helper.o defines memset/memcpy as jumps to os_mem_set/os_mem_copy, whose `__builtin_mem*` became calls
  back to memset/memcpy: an endless tail-jump loop in kmod start under the kext-load lock (the NVMe driver never
  loaded, no root disk). Fixed in 8beefa2/7a5e991 (gcc_helper.o not linked; build fails on kernel-symbol collisions).
- **L1 (control device, RM client, card info): PASS.**
- **L2 (GPU open): FAIL.** Order in RmInitAdapter: kgspInitRm (GSP boot) runs before RmInitNvHal and RmInitX86Emu, so
  the first open **booted GSP-RM on our layer** and then failed at x86emu:
  `os_map_kernel_space: won't map address 0x0!` -> `RmInitX86EmuState: x86emu can't map phys addr 0x00000` ->
  `RmInitAdapter failed! (0x32:0xffff:2256)`. Cause: primary_vga is true (boot console in BAR1, only GPU), x86emu maps the
  BIOS data area at physical 0 cached; our os_map_kernel_space refused 0 in every mode, Linux only refuses it uncached.
  **Fixed in 150e752** (build6): cached 0 is mapped, UC/WC still refused.
- **After the failure: WPR2 stays up.** RmShutdownAdapter unloads GSP-RM only from gpuStateDestroy, which exists after
  RmInitNvDevice; a failure between kgspInitRm and that point leaves WPR2 up, and every later open in the same boot stops
  in `_kgspBootGspRm: unexpected WPR2 already up` / `RmInitAdapter failed! (0x62:0x40:2205)` (block E, three times).
  Linux behaves the same (FLR only when the RM asks, GB10B/GB10C only). **D-K25 / bf59926**: os_pci_trigger_flr does a
  real FLR and the K1 option `xnvgflr=1` resets the function after a failed rm_init_adapter. The GPU advertises FLR
  (DevCap bit 28 = 1, pci.txt); whether an FLR brings WPR2 down on GB207 is not yet validated.
- **Screen freeze at GSP boot (08:45:57).** The firmware framebuffer (BAR1 + 0) stops showing when GSP-RM takes the card,
  the same black flash the reference driver shows on the Apple logo before its own display driver relights the screen. On K1 nothing
  relights it until NVGDisplay/NVKMS takes over the display; the system stays usable remotely.

## Findings from the exploration (A-H, G2)

- **A, PCI**: link 8 GT/s x8 (Gen3 root port; card caps 32 GT/s); BAR0 0xf8000000 64 MiB, BAR1 0x840000000 64 MiB,
  BAR3 0x844000000 32 MiB, I/O 0x1000/128, ROM 0xfc000000/512 KiB; ReBAR capability present at 0x134 but not enabled
  (bridge prefetchable window is exactly 96 MiB = BAR1 + BAR3); MSI (0x48, 16 vectors) disabled, MSI-X at 0xb0;
  boot framebuffer 1920x1080, rowbytes 8192, 8.4 MiB at BAR1 + 0. Details: pci.txt, gop.txt, ioreg-gpu.txt.
- **B, kernel log** (nvrm-log.txt): no Xid, no panic. Stubs on the first open: os_get_acpi_rsdp_from_uefi,
  nv_acpi_methods_init / _dsm / _dod (no ACPI _DSM/_DOD for the RM: power/backlight features off, not fatal),
  os_flush_cpu_cache_all (Linux x86_64 also returns NOT_SUPPORTED), os_get_grid_csp_support, os_is_grid_supported,
  nv_get_updated_emu_seg (NVIDIA's default ROM segments kept). `iovaspaceDestruct_IMPL: 1 left-over mappings in IOVAS
  0x100` on the failure path: one DMA mapping made before x86emu is not undone (leak candidate, watch it).
- **C, RMT ABI robustness**: every malformed call fails cleanly (bad selectors, scalar counts, sizes 0/16385, NULL /
  unmapped / kernel / read-only pointers, unknown escapes, short RM_ALLOC, bad map/unmap); 64 and 256 connections fine;
  kill -9 of a process with open connections and a waiter cleans up (XnuNvgRMT 4 -> 0). **Bug**: IOServiceClose
  blocked while another thread of the process sat in event wait (4.70 s, until the wait timed out). Fixed in bf59926
  (close wakes the waiters; timeout clamped to one day).
- **D, NV0000 controls (no GPU)**: build version 620.70.06 (r621_02-172), CPU and chipset info answer. **Bug**: CPU
  clock read 0 MHz (in-kernel sysctlbyname("machdep.tsc.frequency") gives 0). Fixed in bf59926 (TSC measured against
  mach_absolute_time over 50 ms).
- **E, three GPU opens**: no IOKit object growth per attempt (ioclasscount steady), crumb +6 per attempt
  (10 -> 28 gpu-init-failed), each fails at WPR2 (see above).
- **F/G/H**: data packages for NVGDisplay (xnu-nvg kernel/display/runs/k1-boot1), NVGFramebuffer
  (nvgfb-k1-ro.tgz) and NVGAccelerator (nvga-k1ro.tgz), all read-only.
- **G2, 68 read-only NV0000 controls**: all return through the escape in < 0.03 ms; errors are exactly the RM's with no
  GPU attached or no admin rights (0x1b, 0x1f, 0x40, 0x56, 0x57). `rmapiLockIsOwner() && rmGpuLockIsOwner() @
  client_resource.c:1252` (SYSTEM_GET_CLASSLIST -> 0x2f) is RM design with gpusLockableMask 0, not a layer bug.
  OS_UNIX_GET_CONTROL_FILE_DESCRIPTOR and OS_GET_GPU_INFO have no handler in 620.70.06. GPU UUID
  GPU-ed597e12-fdac-ab84-914c-1a9f12a2e609.

## Recovery question (C of the round): FLR and secondary bus reset

- GPU 01:00.0 DevCap = 0x112c8e21: **bit 28 = 1, FLR supported.** The audio function 01:00.1 (0x012c8e21) has no FLR.
- Parent bridge GPP0 00:01.1 (AMD 1022:1633, PCIe root port): Bridge Control (0x3E) is not in the registry and config
  space needs root, so bit 6 (Secondary Bus Reset) could not be read. SBR is a required writable bit of every type-1
  bridge header, so the fallback exists architecturally; its current value and any platform restriction stay unverified.

## Builds made after this boot (not booted yet)

- build6 = 150e752 (x86emu address 0): XnuNvgRM 2dced6e5...
- build7 = bf59926 (FLR + xnvgflr=1, close wakes waiters, TSC measured): XnuNvgRM
  c75643ddc440eb801eaf72424d18becab675a6090dca826920e8c8156cb3ed53; display-out7 NVGDisplay f476a1cb...
- display-out8 = 2ffb9b9 (NVGDisplay D-D14 console restore): 920ca0f72eaafd50164169af836c324ca88c299e32e9f043459ddef61b338ecc

## Files

- nvrm-log.txt: every NVRM / XnuNvgRM / K1 kernel line of this boot.
- ioreg-gpu.txt: GPU, audio, parent bridge, XnuNvgRM with four XnuNvgRMT clients.
- pci.txt: decoded PCIe capabilities, BARs and bridge windows (no raw config space: needs root).
- gop.txt: firmware framebuffer and display data (no EDID on this boot).
- opencore.txt: boot-args and kernel-collection lines of the OC log, the stick's Kernel/Add list.
