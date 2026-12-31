# Interruptores de entorno (NVG_*)

Generado por `tools/interruptores.py`; no editar a mano. 114 interruptores que lee el código (sin pruebas).

| Interruptor | Se lee en |
|---|---|
| `NVGA_FAKE` | `kernel/accel/host/ctl/fake_mac.c` |
| `NVGA_FAKE_DIR` | `kernel/accel/host/ctl/fake_mac.c` |
| `NVGA_FAKE_VERBOSE` | `kernel/accel/host/ctl/fake_mac.c` |
| `NVGGL_APPLE` | `gl/gld/nvggl/nvggl.c` |
| `NVGGL_EXTRA` | `gl/gld/nvggl/nvggl_nvidia.c` |
| `NVGGL_LAYER` | `gl/gld/nvggl/nvggl_nvidia.c` |
| `NVGGL_LOG` | `gl/gld/nvggl/nvggl.c` |
| `NVGGL_RENDERER` | `gl/gld/nvggl/nvggl.c` |
| `NVGGL_VSYNC` | `gl/gld/nvggl/nvggl_vsync.c` |
| `NVGGL_VSYNC_LEAD_US` | `gl/gld/nvggl/nvggl_vsync.c` |
| `NVGGL_ZC` | `gl/gld/nvggl/nvggl_nvidia.c` |
| `NVGGL_ZC_REFRESH_FIRST` | `gl/gld/nvggl/nvggl_nvidia.c` |
| `NVGMETAL_MFX_PROBE` | `metal/frontal/NVGMTLMetalFX.m` |
| `NVGMETAL_MFX_PROBE_JITTER` | `metal/core/nvg_ngx.c` |
| `NVGMETAL_PROBE_CLAIMS` | `metal/frontal/NVGMTLCaps.m` |
| `NVGMETAL_RAYTRACING` | `metal/frontal/nvg_frontal.c` |
| `NVGMETAL_VIDEO` | `metal/frontal/NVGMTLVideo.m` |
| `NVGMSL_FC` | `metal/frontal/tools/nvgmetal_msl.m` |
| `NVGVIDEO_BGRA` | `metal/video/vtplugin/NVGVideoDecoder.c` |
| `NVGVIDEO_ENCODE` | `metal/video/vtplugin/NVGVideoEncoder.c` |
| `NVGVIDEO_GPU_HOST` | `metal/video/gpu/nvgvideo_gpu.c` |
| `NVGVIDEO_H264_LEVEL` | `metal/video/nvg_vdec_session.c` |
| `NVGVIDEO_HOLD` | `metal/video/vtplugin/NVGVideoDecoder.c` |
| `NVGVIDEO_HOST` | `metal/video/nvg_video.c`, `metal/video/nvg_vt.c` |
| `NVGVIDEO_INTERLACED` | `metal/video/vtplugin/NVGVideoDecoder.c` |
| `NVGVIDEO_MAX_DECODER_PIXEL_RATE` | `metal/video/vtplugin/NVGVideoDecoder.c` |
| `NVGVIDEO_MAX_ENCODER_PIXEL_RATE` | `metal/video/vtplugin/NVGVideoEncoder.c` |
| `NVGVIDEO_OWN_POOL` | `metal/video/vtplugin/NVGVideoDecoder.c` |
| `NVGVIDEO_PLUGIN` | `metal/video/gpu/avplay.m`, `metal/video/gpu/vtenc.m`, `metal/video/gpu/vthw.m`, `metal/video/gpu/vtref.m`, `tools/tanda/sondas/bgra.m` |
| `NVGVIDEO_RUNTIME` | `metal/video/vtplugin/NVGVideoDecoder.c` |
| `NVG_ALLOC_RETRY_MS` | `metal/core/nvg_device.c` |
| `NVG_ALT` | `tools/iconos/swap.m` |
| `NVG_ANGLE_METAL` | `metal/frontal/NVGMTLDevice.m` |
| `NVG_BUFFER_VIEW` | `metal/frontal/NVGMTLPresent.m` |
| `NVG_CB_TRACE` | `metal/core/nvg_queue_fin.inc` |
| `NVG_CB_TRACE_SLOW_MS` | `metal/core/nvg_queue_fin.inc` |
| `NVG_COMPILE_JOBS` | `metal/frontal/NVGMTLPipelineCache.m` |
| `NVG_COMPILE_PARALLEL` | `metal/frontal/NVGMTLResources.m` |
| `NVG_COMPILE_TIMEOUT` | `native/inproc/nvg_s3_compile.c` |
| `NVG_CONTROL_DUMP` | `native/guest_entry.c`, `native/vfd/vfd_controls.inc`, `native/vfd/vfd_generic.inc` |
| `NVG_CRASH_LOG` | `metal/frontal/NVGMTLDevice.m` |
| `NVG_CUDA_CUBIN` | `native/inproc/rt_probe_cuda_api.h`, `native/inproc/rt_probe_cuda_img.h`, `native/inproc/rt_probe_cuda_mem.h`, `native/inproc/rt_probe_cuda_vk.h` |
| `NVG_CUDA_MANAGED` | `native/inproc/rt_probe_cuda_mem.h` |
| `NVG_CUDA_PERF_BOOST` | `native/vfd/vfd_controls.inc` |
| `NVG_CUDA_RUNTIME` | `native/cuda/nvg_cuda_dylib.c` |
| `NVG_DONE_SPIN_US` | `metal/core/nvg_queue_colas.inc`, `tools/medicion/bench_eventos.m` |
| `NVG_DRIVER_DIR` | `native/inproc/nvg_loader.c` |
| `NVG_DRIVER_VERSION` | `native/inproc/nvg_loader.c` |
| `NVG_DYN_FILL_CLAMP` | `metal/core/nvg_device.c` |
| `NVG_ELF_SIGNED` | `native/inproc/nvg_loader.c` |
| `NVG_EVENT_TRACE` | `native/guest_events.c` |
| `NVG_FATBIN_PTX_FILTER` | `native/cuda/tools/nvg_fatbinary.c` |
| `NVG_FD_TRACE` | `native/guest_fd.c` |
| `NVG_FETCH_LOCAL` | `metal/core/nvg_device.c` |
| `NVG_FPS_LIMIT` | `metal/core/nvg_present_tick.h` |
| `NVG_FRAME_STATS` | `metal/core/nvg_present_tick.h` |
| `NVG_GAME_GPU_PRIORITY` | `metal/core/nvg_device.c`, `metal/frontal/nvg_frontal.c`, `tools/tanda/sondas/gameprio.m` |
| `NVG_GL_BRIDGE` | `metal/frontal/NVGMTLGL.m` |
| `NVG_GL_FAST_FLUSH` | `metal/frontal/NVGMTLSync.m` |
| `NVG_GL_PLUGIN_VERSION` | `metal/frontal/NVGMTLGL.m` |
| `NVG_GL_WAIT_EVENT` | `metal/frontal/NVGMTLDevice.m` |
| `NVG_HANG_TRACE` | `metal/frontal/NVGMTLCommands.m` |
| `NVG_IDLE_RELEASE` | `metal/core/nvg_device.c` |
| `NVG_IO_TRACE` | `native/inproc/nvg_loader.c` |
| `NVG_LAZY_DEVICE` | `metal/frontal/NVGMTLDevice.m` |
| `NVG_LINK_INTERPOSE` | `native/inproc/nvg_loader.c` |
| `NVG_LINK_TRACE` | `native/inproc/nvg_loader.c` |
| `NVG_LOG_STDERR` | `include/nvg_log.h` |
| `NVG_MANIFEST` | `native/inproc/nvg_loader.c` |
| `NVG_MEMLIMIT_PRIME` | `native/inproc/nvg_loader.c` |
| `NVG_MESH` | `metal/core/nvg_device.c` |
| `NVG_METAL4` | `metal/frontal/NVGMTLMetal4.m` |
| `NVG_MT_BUNDLE` | `metal/shader/ws_gpu/ws_gpu.m` |
| `NVG_NGX` | `metal/frontal/nvg_frontal.c` |
| `NVG_NGX_LOG` | `native/ngx/nvg_ngx_probe.cpp`, `native/ngx/v2/nvg_ngx_probe.cpp` |
| `NVG_NGX_PROFILE` | `native/ngx/v2/nvg_ngx_probe.cpp` |
| `NVG_NOCOPY_REPLAY` | `metal/core/nvg_args.c` |
| `NVG_NOTE_ALL` | `native/nvg_note.h` |
| `NVG_NVML` | `native/inproc/nvg_loader.c` |
| `NVG_OFFLINE_COMPILE` | `native/inproc/nvg_loader.c` |
| `NVG_OPTIONAL_CUDA` | `native/inproc/nvg_loader.c` |
| `NVG_OPTIONAL_MANIFEST` | `native/inproc/nvg_loader.c` |
| `NVG_OPTIONAL_TRACE` | `native/guest_entry.c`, `native/inproc/nvg_loader.c` |
| `NVG_OPTIX_CACHE_DIR` | `native/inproc/rt_probe_optix.h` |
| `NVG_P3_DIRECT` | `metal/core/nvg_present_p3.c` |
| `NVG_PAGEABLE` | `metal/core/nvg_device.c`, `tools/vram/mtl_presion.m` |
| `NVG_PASS_DUMP` | `metal/frontal/NVGMTLDiagDump.m` |
| `NVG_PASS_DUMP_AIR` | `metal/frontal/NVGMTLDiagDump.m` |
| `NVG_PB_ANY_DEVICE` | `shader/nvvm_graphics/pb/fsi/fsi_baseline.c`, `shader/nvvm_graphics/pb/task/pair/task_pair.c`, `shader/nvvm_graphics/pb/task/task_baseline.c` |
| `NVG_RECOVER` | `metal/core/nvg_device.c`, `metal/frontal/tools/nvgmetal_recover.m`, `tools/vram/mtl_presion.m` |
| `NVG_RECOVER_TEST` | `metal/core/nvg_device.c` |
| `NVG_REFUSED_DIR` | `metal/frontal/tools/nvgmetal_compute.m`, `metal/shader/nvg_shader.c` |
| `NVG_RUNTIME_LIB` | `native/inproc/nvg_ngi.c` |
| `NVG_S3_DUMP_ALL` | `native/inproc/nvg_s3_pipeline.c` |
| `NVG_S3_DUMP_REFUSED` | `native/inproc/nvg_s3_pipeline.c` |
| `NVG_SANDBOX_RUNTIME_DEFAULT` | `native/inproc/nvg_loader.c` |
| `NVG_SHADER_DUMP` | `metal/frontal/NVGMTLResources.m` |
| `NVG_SLOW_US` | `native/guest_consumers.c`, `native/guest_entry.c`, `native/nvrm_backend.c` |
| `NVG_SPI_CENSUS` | `metal/tools/spi-census/spi_census.c` |
| `NVG_SPI_CENSUS_SECONDS` | `metal/tools/spi-census/spi_census.c` |
| `NVG_STDERR` | `native/nvg_stderr.h` |
| `NVG_SUBMIT_SPIN_US` | `metal/core/nvg_queue_colas.inc` |
| `NVG_TESSELLATION` | `metal/core/nvg_device.c` |
| `NVG_TEXEL_BUFFER` | `metal/core/nvg_device.c` |
| `NVG_TEX_RECYCLE` | `metal/core/nvg_texture_reciclado.inc` |
| `NVG_VKAPPS_DUMP` | `native/wsi/nvg_vkapps.m` |
| `NVG_VKAPPS_DUMP_AT` | `native/wsi/nvg_vkapps.m` |
| `NVG_VKAPPS_STATS` | `native/wsi/nvg_vkapps.m` |
| `NVG_VM_EXEC` | `native/fd_vm_bridge.c` |
| `NVG_VM_FIXED` | `native/fd_vm_bridge.c` |
| `NVG_VM_TRACE` | `native/guest_consumers.c`, `native/guest_entry.c`, `native/guest_fd.c`, `native/io_trace.h`, `native/vfd/vfd_map.inc` |
| `NVG_VRAM_GATE` | `metal/core/nvg_device_mem.inc`, `tools/tanda/sondas/vramgate.m` |
| `NVG_VRAM_HEADROOM_MB` | `metal/core/nvg_device_mem.inc` |
| `NVG_WS_RESERVE_MB` | `metal/core/nvg_device_mem.inc` |
