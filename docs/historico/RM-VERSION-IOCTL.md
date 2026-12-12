# Stage 32: first typed NVIDIA Linux ioctl, version query only

Physical stage 31: internal 258017, legacy 624/122, guest 663/83; 24 native fixtures and 33 Python passes, six skipped. Integrated hardware probe caps=0x7, one open and close, two successful capability calls, last_io=0. Full stage 30 guest JSON confirms four ioctl imports (libc GLIBC_2.2.5) and remaining dynamic import is dladdr1 GLIBC_2.3.3, not dladdr. Forecast guest 667/79, legacy unchanged. Bound ioctl does not imply generic ioctl compatibility.

Source contracts: NVIDIA open-gpu-kernel-modules tag 620.70.06, kernel-open/common/inc/nv-ioctl.h and nv-ioctl-numbers.h, src/nvidia/arch/nvalloc/unix/src/osapi.c RmPerformVersionCheck. Linux _IOWR('F',210,72) = 0xc04846d2; cmd ASCII '2' (50), reply recognized 1, 64-byte version string. reference-driver 7ae653dbff8efc919f5f09c115683eba42e2ce5b NVRM.cpp sEsc and NV_ESC_CHECK_VERSION_STR (4177-4203, 4249-4253) accept selector 1, scalar command 210 and exact 72-byte input/output. Adapter constructs its own zeroed query, calls only that selector/command combination on a registered control connection, requires exact reply length, recognized reply and nonempty terminated string. No version fabrication. Physical test compares real RM response to 620.70.06 and refuses mismatches.

Guest variadic ioctl binding accepts only exact full Linux word and query mode; other requests return ENOTTY, other version commands ENOTSUP, wrong fd EBADF or ENOTTY. No argument fetched for unknown request. No arbitrary RM escapes, XFER, nested pointers, memory mappings or GPU execution. Host registry optional typed callback preserves old fixtures and resets on shutdown. Mock test proves alias, error copyback, malformed response and unknown-word refusal; physical probe uses real shared ABI resolved ioctl pointer. Pointer must be valid guest memory; not an IPC sandbox. IO errors map conservatively to EIO. Strict/relaxed checks remain unsupported; no actual proprietary code executed. reference-driver unchanged.

References:
https://github.com/NVIDIA/open-gpu-kernel-modules/blob/620.70.06/kernel-open/common/inc/nv-ioctl.h
https://github.com/NVIDIA/open-gpu-kernel-modules/blob/620.70.06/kernel-open/common/inc/nv-ioctl-numbers.h
https://github.com/the reference driver/blob/7ae653dbff8efc919f5f09c115683eba42e2ce5b/kexts/NVRM/NVRM.cpp#L4177-L4253
