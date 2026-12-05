# metal/fork-own: our own code from the fork's Metal plugin, reused as is

Isaac (2026-12-05 00:06Z): NullMoth's code is a reference only, but the code that Isaac or Claude added to the fork
(TheFormidable/nvidia-macos-driver) is reused directly. This directory holds the parts of the fork's `plugin/` that are
entirely ours, copied unchanged from the fork at 7ae653db, with the host tests that prove them.

"Ours" is measured, not assumed: `git blame` on the full clone, author `Claude` or `TheFormidable`, every line. A file
with any line from NullMoth Systems or another contributor is not here (it stays a reference): `nvmtl_loss.h`,
`nvmtl_tex_upload.h`, `nvmtl_log_failure.h`, `nvmtl_plane_seed.h`, `nvmtl_schedule_policy.h`,
`nvmtl_spvcache_name.h`, and the large files (`nvmtl_vk.c`, `NVMTLObjects.m`, `NVMTLDevice.m`, ...) whose own lines
are patches inside NullMoth's code. For the same reason three of the headers here have no test here:
`test_plane_alias.c` needs the mixed `nvrm_surfshare_abi.h`, `test_surf_private.c` needs `nvmtl_log_failure.h`, and
`test_up_reap.c` needs `nvmtl_tex_upload.h`.

The kernel side of the same work (`kexts/NVRM/accel/`: page-off without the accelerator lock, the surface fence wait,
two-plane surfaces, the OpenGL bundle choice, `nvaccel_*.h`) goes to NVGAccelerator, not here.

| header | fork commit | what it decides | NVGMetal phase | how it fits |
|---|---|---|---|---|
| `nvmtl_fence.h` (+ `nvrm_fence_abi.h`) | 480dcf91 | which surfaces a command buffer holds and when the kernel's surface fence is used | F3 | the bookkeeping is reused; the kernel calls become NVGA's `NVGA_SEL_HOLD` (OPEN/ARM/ARM_FD/CANCEL), not the fork's fence ABI (`nvrm_fence_abi.h` is here only for the test) |
| `nvmtl_plane_alias.h` | 09f6297d | two-plane IOSurfaces (NV12, ...) with each plane in the accelerator's VRAM | F3/F4 | NVGA reads each plane's geometry from the IOSurface itself: SURF_GRANT/EXPORT name the plane, no byte-range export |
| `nvmtl_plane_group.h` | 09f6297d | the planes of one surface published together (one lock, one submission) | F3/F4 | as is |
| `nvmtl_surf_private.h` | 7006cfd9 | a single-plane surface drawn through a private image, and binds that need not wait for its copy-out | F3 | as is |
| `nvmtl_zero_scan.h`, `nvmtl_ws_capture.h` | 02f4b2a8 | WindowServer: an all-zero surface cleared on the GPU, work off its main thread while capturing | F4 | as is |
| `nvmtl_cmd_life.h` | b745151f | which command buffers a released texture must outlive (the image grace) | F2 | next to nvg-core's deferred release by queue value |
| `nvmtl_idle_wait.h` | 37df4736 | Apple's OpenGL renderer waiting for an idle buffer or texture: woken, not polled | F2/F4 | as is (OpenGL apps run on Metal) |
| `nvmtl_fast_flush.h` | 9a8181e0 | `commitAndWaitUntilSubmitted` submits on the committing thread | F2 | as is |
| `nvmtl_cb_lean.h` | 338e6ca5 | what a command buffer makes up front and what on first use | F2 | as is |
| `nvmtl_texrc.h` | eacef9f1 | dead textures of a recurring shape keep their image and memory | F2 | as is |
| `nvmtl_draw_cache.h` | e4268830 | draw bindings a VkCommandBuffer already holds | F2 | as is (NVGMetal also records Vulkan) |
| `nvmtl_up_reap.h` | d79d48d3 | finished asynchronous texture uploads given back without waiting | F2 | as is |
| `nvmtl_argbuf_elems.h` | 7cd1bcb5 | how many `[[id]]`s an argument-buffer member takes and where each handle word is (AIR metadata) | F2 | with air2nvvm's argument buffers |
| `nvmtl_fc_refusal.h` | 9a8181e0 | remembering a refused function-constant variant | F1/F2 | for NVGMetal's pipeline cache of refusals |

Not copied, although ours: `nvmtl_cvar.h`, `nvmtl_cvar_seed.h` and `nvmtl_a8_fetch.h` work on SPIR-V
specialization and SPIR-V rewriting, which NVGMetal does not have (AIR -> NVVM -> NVIDIA's compiler; the threadgroup
size is a variant built by nvg-core); `nvmtl_dlss_views.h` waits for MetalFX -> NGX; `nvmtl_res2_nowait.h` waits for a
VRAM pager; `nvmtl_switch_defaults.h`, `nvmtl_gl_diag.h`, `nvmtl_os_major.h` and `NVMTLPhotoBooth.m` are switches,
diagnostics and app-specific behaviour to take when the code that needs them arrives.

`metal/core/test_core.sh` builds and runs every test in `tests/` (ASan and UBSan).
