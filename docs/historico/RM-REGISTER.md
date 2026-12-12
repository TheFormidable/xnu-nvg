# Stage 35: typed RM descriptor registration

Stage 34 physical validated: control index 369, device/alias 370, opened=closed=2, RM 620.70.06; 27 native fixtures and 34 Python passes, six skipped. Guest 667/79. Production goal per REF-PRODUCTION.md.

Correction to stage 34 audit: reference-driver NVRM.cpp default forwards to rm_ioctl; NVIDIA escape.c handles NV_ESC_REGISTER_FD (201, exact 4-byte Linux payload). nv_get_file_private in reference-driver os-xnu2.cpp calls nv_xnu_lookup_fd, whose unbound-index fallback is same-process. Registration retains control nvfp until device cleanup. No selector 3 binding needed for standalone unbound clients. Linux supports control->control too; this first profile deliberately only supports device->control, forbids repeated registration, rejects other fd roles, no cycles. Translate live guest control fd to actual selector 2 index, not guest number. Retain parent object until final physical device close, including transport failure after attempted registration (ambiguous commit, no retry). Release child before parent; no stale slot reuse. No fake success or generic escape. Default backend does not activate registration; explicit nvg_nvrm_start_registration_probe only in dedicated unprivileged process with no other NVRM clients or bound indices. This is a caller contract, not enforcement of process isolation. Production integration needs explicit identity strategy compatible with other clients, kernel teardown audit and control->control support. No GPU commands or RM object allocations.

Run normal gate and existing physical probe, then separately python3 nvrm_register_probe.py. No root. Real registration is stateful but does not allocate VRAM. RM return translated by existing IOKit escape method; physical success still needs user validation. Do not run in WindowServer or ref. No reference-driver edits. No new relocations.

Sources:
https://github.com/NVIDIA/open-gpu-kernel-modules/blob/620.70.06/src/nvidia/arch/nvalloc/unix/src/escape.c#L913-L996
https://github.com/the reference driver/blob/7ae653dbff8efc919f5f09c115683eba42e2ce5b/kexts/NVRM/NVRM.cpp#L779-L798
https://github.com/the reference driver/blob/7ae653dbff8efc919f5f09c115683eba42e2ce5b/kexts/NVRM/os-xnu2.cpp#L1699-L1710
