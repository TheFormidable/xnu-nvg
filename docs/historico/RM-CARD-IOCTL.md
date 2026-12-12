# Stage 33: physical NVIDIA card enumeration

Stage 32 physical validation: 667 bound, 79 pending guest; 624/122 legacy; 25 native fixtures and 34 Python tests passed, six skipped. RM query returned actual version 620.70.06, reply 1. No GPU execution.

Add NV_ESC_CARD_INFO (200) Linux x86-64 72-byte records. Accept only full _IOWR('F',200,N*72) request, N=1..128; reject malformed words before accessing varargs. The reference-driver NVRM service returns one adapter. Query exactly one record via IOKit selector 1, scalar 200; validate valid flag, NVIDIA vendor, device ID, PCI slot/function, minor zero. Return real fields, sanitize padding, zero unused output records. No fabricated GPU IDs or BAR sizes. BAR aperture size is not VRAM capacity. No arbitrary RM dispatch, memory mapping, device opening or GPU execution. Guest writable pointers are trusted in-process; no IPC sandbox. Physical probe queries 32 records, reports PCI identity and BAR sizes, never maps BARs. Synthetic test validates malformed requests, bounds, aliases and unchanged output on failure. No additional relocations expected. reference-driver unchanged.

Source contracts:
https://github.com/NVIDIA/open-gpu-kernel-modules/blob/620.70.06/kernel-open/common/inc/nv-ioctl.h
https://github.com/NVIDIA/open-gpu-kernel-modules/blob/620.70.06/kernel-open/nvidia/nv.c
https://github.com/the reference driver/blob/7ae653dbff8efc919f5f09c115683eba42e2ce5b/kexts/NVRM/NVRM.cpp#L4232-L4248
