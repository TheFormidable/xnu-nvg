PC3, reinicio18 (NVGGL with 95b5d324): gld_spy_probe 7200 1920x1080 big (2 min, 60 Hz), 7200/7200 good, 0 Xid.
60 lines "per frame over 120": present p50 3.56 ms (min 3.46, max 7.09); Apple's glBlitFramebuffer + glGetError
p50 1.06 ms (min 1.02, max 4.39); the rest (NVIDIA's side) p50 2.50 ms. Route: CPU copy, not IOSurface: the
1920x1080 present surface was refused at import (GL error 0x505, surface 333) and NVGGL fell back to the CPU copy.

Why 1080p was a CPU copy (22-dic, gld_spy_probe with NVG_IO_TRACE): NVIDIA's GL imports the NVGA plane (0x7e9000,
granted 0x870000, 2 MiB-backed) and reserves its VA with huge pages (flags 0xa0000, attr 0x1822004, attr2 0x100004,
size 0x7e9000). generic_va_profile (native/rm_heap_profile.h) refused PAGE_SIZE_HUGE_2MB sizes that are not whole
2 MiB (NVG_HEAP_REFUSED rc=95), so glImportMemoryFdEXT answered GL_OUT_OF_MEMORY (0x505). 958x713 and 1920x1024 never
asked huge pages; 2048x1024 is whole 2 MiB. Fix: any whole 4 KiB pages; RM rounds up and its size is kept.
Validated without installing (installed bundle copy with the new libnvg_abi, NVG_RUNTIME_LIB), 1200 frames each,
PASS, no NVG_HEAP_REFUSED, no new Xid (the one Xid of this boot, 13:47, is pid 27934 gp-volexit, not ours):
  1920x1080 IOSurface: present 1.03-1.45 ms per frame, Apple's blit 0.86-1.04 ms (was CPU copy, 3.56 ms p50)
  958x713   IOSurface: 1.24-1.67 ms, blit 1.12-1.38 ms
  2560x1440 IOSurface: 1.25-2.15 ms, blit 0.95-1.21 ms
