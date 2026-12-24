# /dev/nvidia-uvm for the optional CUDA module

> **Nota (24-dic-2026):** la refactorización movió ficheros. `air2nvvm.cpp` está en `shader/nvvm_graphics/air2nvvm/src/`, las carpetas `s145`–`s148` se retiraron (lo vivo en `native/ngx/`, `native/inproc/cubin/`, `tools/cuinit/`) y las sondas Python de la raíz se borraron. Las rutas antiguas que siguen aquí son historia.

**Versión:** las tandas GPU descritas aquí corresponden al baseline físicamente validado 620.70.06. El objetivo de build actual es 620.85.02; la compilación de sus 119 fuentes UVM contra ukc no equivale a validar memoria gestionada ni CUDA en la RTX 5050. Repetir la tanda K1 CUDA/UVM antes de atribuirle esos resultados.

## Estado (19-dic-2026)

CUDA no es prioritario, pero ya pasa de punta a punta en la RTX 5050. Necesita XnuNvgRM compilado con `--uvm` (`xnvg-uvm=ready`; desde reinicio10 también lleva `XnuNvgUVMFault` para la memoria gestionada). La prueba es `tools/tanda/70-cuda.sh DIR api,dylib,vk,optix,managed`, con el cerrojo de la GPU. Las rondas están en `k1-results/cucNN` y `k1-results/oxNN`.
- En la GPU pasan:
  - contexto primario (el 801 está arreglado), `cuMemAlloc`, cubin sm_120 y kernels;
  - memoria gestionada;
  - IPC entre dos procesos;
  - interop con Vulkan (memoria y semáforo);
  - cudart, NVRTC y cuBLAS;
  - cuFFT, cuRAND, cuSPARSE, cuSOLVER, NPP, nvJPEG y cuDNN 9 (ids 51-81, con libstdc++, libgcc_s y zlib de conda-forge): validadas en GPU con una prueba básica cada una (`tools/cuda-libs-prueba.sh`, `k1-results/cuda-libs1`; cuDNN sobre reinicio17);
  - CUPTI (id 82): conectada, **no funciona** (22-dic, GPU: carga y activa la traza, pero
    `cuptiGetLastError` = INVALID_DEVICE y llegan 0 registros; causa sin determinar; salidas en `k1-results/cuda-libs4`). Las librerías `nvperf` (métricas de hardware) no están conectadas;
  - OptiX trace y denoiser.
- Programas nativos de macOS:
  - `native/cuda/build_cuda_dylib.sh` crea `libcuda.dylib` y las de cudart, NVRTC y cuBLAS, que traen las bibliotecas ELF de NVIDIA.
  - `tools/cuda-toolkit.sh` baja las del toolkit 12.9 de PyPI, con SHA-256.
- llama.cpp (`tools/cuda-llama.sh deps|build|run|ops`) compila con clang `-x cuda` y corre en la GPU. ox27 (reinicio11, 0 Xid): Qwen3.5-9B Q4_K_M con 30/33 capas a 35,4 tokens/s, `test-backend-ops` 13 621 OK y 0 FAIL, tanda `70-cuda.sh api,dylib,vk,optix,managed` 36 PASS (memoria gestionada incluida). En el baseline 620.70.06, el NVML de NVIDIA sirvió por defecto (ox35–ox37: RTX 5050, 8151 MiB, temperatura y potencia; NGX arrancó con él); para el build 620.85.02, el NVML propio es el predeterminado y las tablas de arquitectura/exportación no verificadas quedan desactivadas hasta auditar el binario nuevo. Validación final ox38 (todo por defecto, 0 Xid): `70-cuda.sh api,dylib,vk,optix,managed` 37 PASS, 0 FAIL, 1 INFO (el contexto primario que retiene la librería tras el denoiser) y NGX `Init` 0x1 con MetalFX PASS.

### Compilar programas CUDA en macOS

NVIDIA no publica nvcc para macOS. Como hace el driver de referencia, el código CUDA se compila con clang `-x cuda` (LLVM 19.1.7 oficial, con NVPTX) contra un árbol de toolkit propio (`vendor-local/cuda-sdk`, montado por `native/cuda/build_cuda_dylib.sh`):
- cabeceras y libdevice de CUDA 12.9 (wheels de PyPI, `tools/cuda-toolkit.sh DIR sdk`);
- `bin/ptxas` y `bin/fatbinary`: programas nuestros que llaman al compilador PTX (libnvidia-ptxjitcompiler) y a libnvfatbin de NVIDIA a través de sus dylib;
- `lib/`: las dylib de trampolines (libcuda, libcudart, libcublas, libcublasLt, libnvrtc, libnvidia-ml, libnvfatbin).
El fatbin lleva un cubin sm_90 y el PTX; libcuda compila el PTX para sm_120 con su JIT la primera vez (en llama.cpp, unos 3,5 min; después va a la caché).

Ajustes de clang 19 que hacen falta (`tools/cuda-llama.sh`, solo opciones y cabeceras nuestras, sin parchear NVIDIA ni LLVM):
- `-D_ALLOW_UNSUPPORTED_LIBCPP` y `-Xclang -target-sdk-version=12.5`: con `-isysroot`, clang pasaba la versión del SDK de macOS como versión de CUDA y usaba la API de lanzamiento antigua.
- `native/cuda/compat/math.h`: el SDK de macOS declara `int __signbitd(double)` y el envoltorio CUDA de clang define `double __signbitd(double)`.
- `-isystem .../clang/19/include/cuda_wrappers` (lo quita `-nostdinc++`), `-Wl,-install_name,@rpath/` y `-Wl,-no_fixup_chains` (el ld de Apple se cae enlazando libggml-cuda).
- `-D__CUDA_ARCH_LIST__=900`, la lista de arquitecturas que nvcc define y que llama.cpp usa para elegir rutas en el host.
- `native/cuda/compat/nvg_cuda_clang_fix.h` con `-include`: clang < 21 pasa al revés el valor y la máscara de `redux.sync` (`__reduce_*_sync`). La tarjeta lo rechaza con Xid 13 «Illegal Instruction Parameter» (ox25, hallado con `NVG_FATBIN_PTX_FILTER`). LLVM 21 ya lo trae corregido.
- `-ffast-math` sin `-ffinite-math-only`: `-use_fast_math` de nvcc conserva inf y NaN, y llama.cpp enmascara con -inf.

`tools/cuda-llama.sh ops [OP]` ejecuta `test-backend-ops` de llama.cpp, que compara cada operación en la GPU con la CPU. `native/cuda/sdk_feat_gpu.cu` prueba en la GPU, una por proceso, las funciones de dispositivo que usa un programa real.

The text below is the original design (December). "NVRM.kext" there means the old kext; today the RM is XnuNvgRM.

## Why

`libcuda.so.620.70.06` runs as the optional slot 32 of the in-process loader. On the RTX 5050 its `cuInit` now gets
through the RM handshake: build version (0x101), the PID share policies (0xd04) and the confidential-compute object
(0xcb33). It then reads `/sys/module/nvidia_uvm` and `/proc/devices` and opens `/dev/nvidia-uvm`. That open returned
ENODEV, so `cuInit` called `UVM_DEINITIALIZE` on the failed descriptor and gave up. This was observed on hardware with
the guard clean (`tools/cuinit/runs/f2-*`, `f3-cc`). CUDA cannot start without a UVM device. NVRM.kext has none, and other kexts
cannot link against it because it declares no `OSBundleCompatibleVersion`.

## Shape

```
libcuda.so (guest)  ── ioctl(/dev/nvidia-uvm) ──▶ guest_entry.c ─▶ uvm_fd.c ── IOConnectCallStructMethod ──▶ NVGUVM.kext
                                                                                                              │
                                                     NVRM::callPlatformFunction("nvUvmOps") ◀── table ────────┘
                                                     rm_gpu_ops_* (NVIDIA RM), sleep gate, client-owner check
```

- **NVRM (the reference driver, `kexts/NVRM/nvrm_uvm*.{h,cpp}`)** returns a versioned table of 39 NVIDIA
  `rm_gpu_ops_*` operations.
  - Each operation runs inside NVRM's sleep gate.
  - The four that take a user's RM client handle check first that the client belongs to the calling process. They are
    `get_gpu_info`, `dup_address_space`, `dup_memory` and `retain_channel`, and the check is RM patch `621`, which
    compares `ProcID`. Upstream UVM leaves `rmCtrlFd` unchecked (NVIDIA bug 1624521).
  - Faults, access counters, confidential computing, NVLink and SR-IOV paging are not offered, because NVRM routes no
    interrupts for them.
- **NVGUVM.kext (`kexts/NVGUVM`)** is a separate kext and a child of NVRM. Since ABI 2 (branch
  `claude/nvguvm-u2u4`) it runs NVIDIA's own `kernel-open/nvidia-uvm` (MIT, 117 sources compiled unmodified) over lkc, a
  Linux kernel layer for it, with `nvUvmInterface*` answered from NVRM's table (version 2: 58 operations, GPU
  registration, the UVM interrupt top half before `rm_isr`, suspend and resume around the sleep gate).
  - Before it registers, it compares the table's ABI version, RM version and every RM structure size, and reads the
    GPU's PCI identity and BARs from NVRM's provider. On any difference it does not start, so the device stays absent.
  - nvidia-uvm starts on the first open of a connection, never when the kext starts, and stops with the kext.
  - One user-client connection is one open file of nvidia-uvm's character device. An ioctl is a scalar call: the
    selector is the command, the input is the address of the parameters in the caller (nvidia-uvm copies them in and out
    itself), the output is the Linux return value. Only the task that opened the connection may use it.
  - `SET_FD` registers a number for the connection in the kext's per-process table, so an ioctl naming a UVM descriptor
    finds its file. Mapping the device (`mmap`) is not offered: there are no Linux VMAs on this platform.
- **xnu-nvg (`native/uvm_fd.c`, `guest_fd.c`, `guest_entry.c`)** handles the guest side.
  - The `UVM` descriptor kind is opened by the path `/dev/nvidia-uvm`. A dup shares the connection, and the connection
    closes with the last descriptor.
  - A UVM descriptor is never inherited or forked. Worker cleanup closes UVM descriptors before the RM descriptors they
    depend on.
  - Each open binds its connection to the kext number `0x10000 + slot` (`SET_FD`).
  - Every ioctl passes through with the guest's own parameter address (the guest runs in the same task), and the
    guest sees nvidia-uvm's own return value; nothing is answered here.
  - The one translation is of descriptor numbers: a `uvmFd` (`UVM_MM_INITIALIZE`, the tools' event trackers) is
    rewritten in a copy to the kext number of that descriptor's connection, and to -1 when it is not a UVM descriptor,
    which nvidia-uvm itself refuses. The ioctl goes on the caller's own connection, as on Linux.
  - RM handles in UVM ioctls (`UVM_REGISTER_GPU`, `REGISTER_GPU_VASPACE`, `REGISTER_CHANNEL`, `UNREGISTER_CHANNEL`,
    `MAP_EXTERNAL_ALLOCATION`, `ALLOC_DEVICE_P2P`) are the guest's names. The client must be a live root of this process
    with its device and subdevice; a VA space, channel or physical memory object is translated through `vfd.c`'s tracked
    ownership only; `hSmcPartRef` must be 0 (no MIG). Anything else is refused here with EINVAL and
    `NVG_UVM_HANDLE_REFUSED`, never sent, and the guest's own handle is given back in its structure.
  - The VA space nvidia-uvm owns (`FERMI_VASPACE_A` with `IS_EXTERNALLY_OWNED | ENABLE_PAGE_FAULTING`, 0x48, base
    0x1000, exactly libcuda's request) is allocated only while this process has a UVM connection on which
    `UVM_INITIALIZE` returned `NV_OK`. A TSG, channel or subcontext on it is refused (`NVG_UVM_VA_NOT_REGISTERED`)
    until `UVM_REGISTER_GPU_VASPACE` succeeded for it on a connection that is still open, so no work can run on it
    before nvidia-uvm services its faults.

**Without NVGUVM.kext nothing changes.** The open still fails with ENODEV, Metal, Vulkan and OpenGL processes never
open the device, and no CUDA or RM state is created for them.

## Phases

| Phase | What | State |
|---|---|---|
| U0 | NVRM `nvUvmOps` table and RM patch 621 (client owner) | built (NVRM, 0 warnings); loaded on the RTX 5050 in the separate test boot (2026-12-03) |
| U1 | NVGUVM.kext: `UVM_INITIALIZE`, `UVM_DEINITIALIZE`, `UVM_PAGEABLE_MEM_ACCESS` (false: no HMM/ATS), `UVM_MM_INITIALIZE` (`NV_WARN_NOTHING_TO_DO`: no MMU notifiers); xnu-nvg descriptor bridge | **passed on the RTX 5050** in the separate test boot (2026-12-03) |
| U2–U4 | NVIDIA's nvidia-uvm itself in NVGUVM (ABI 2): GPU registration, GPU VA spaces, channels, external ranges and mappings, semaphore pools, and fault servicing through NVRM's table v2; xnu-nvg passes every ioctl through | **built** (kext links, every import a macOS KPI; host checks pass); not loaded yet: next step is the separate test boot |

Nothing here answers for nvidia-uvm: what it cannot do on this platform it refuses itself, so `cuInit` fails openly and
never on a faked answer. Without Linux VMAs, `mmap` of the device and pinning of user pages fail with EFAULT, so
managed memory (`cudaMallocManaged`) and the tools' event queues are expected to fail until that exists.

## Physical test boot (2026-12-03)

The test kexts are never installed. A separate OpenCore on a USB stick (the reference driver `tools/uvm_exp_usb.sh`,
branch `claude/nvrm-uvm-exp`) injects `NVRMUVMExp.kext` (the installed 3.0.53 NVRM source plus the table and patch 621,
bundle `*.NVRM.uvmexp`, probe score 2000) and `NVGUVM.kext`. Starting without the stick is the normal boot,
unchanged. `s148/uvm-exp-check.sh` records the boot and runs the Stage 146 guarded cuInit probe.

- The test NVRM owned the card; the installed NVRMFB, NVAccel, NVRMAGDC and NMXAudio attached to it; WindowServer and
  the desktop came up; NVGUVM published `NVGUVMABI=1` and `NVGUVMRm=620.70.06`.
- cuInit opened `/dev/nvidia-uvm` twice and got real answers from the kext: `UVM_INITIALIZE` NV_OK,
  `UVM_MM_INITIALIZE` `NV_WARN_NOTHING_TO_DO`, `UVM_PAGEABLE_MEM_ACCESS` NV_OK (false). It then asked
  `NV0000_CTRL_CMD_SYNC_GPU_BOOST_GROUP_INFO` (0xa04), now an exact read-only root profile, which RM answered NV_OK.
- The next step cuInit takes is outside UVM: `NV01_DEVICE_0` (0x80) on its own root client with
  `vaMode=MULTIPLE_VASPACES` and no explicit params size. The RM profile refuses it (EOPNOTSUPP), so cuInit calls
  `UVM_DEINITIALIZE` and stops. That device profile is the next work item; no UVM ioctl beyond U1 was asked yet.
- That device profile was then added, and the boot was used to follow cuInit as far as it goes (runs `s148-u1d` to
  `s148-u2a`). Each next RM call got an exact profile, a host fixture and a real RM answer: the multi-VA device,
  HOST_GET_CAPS_V2, the subdevice, NV2081_BINAPI with its optional params, GPU_GET_GID_INFO, BUS_GET_PCI_BAR_INFO,
  PCIE_SUPPORTED_GPU_ATOMICS (no P2P), FB_GET_INFO_V2 topology indices, GPU_GET_MEMOP_ENABLE, ALLOC_OS_EVENT on the
  subdevice, GR GPC/TPC masks, GR_GET_CAPS_V2, CE_GET_ALL_CAPS, CE_GET_LCE_SHIM_INFO, GR_GET_SM_ISSUE_RATE_MODIFIER,
  GRMGR_GET_GR_FS_INFO (non-MIG queries only), FB_GET_CAPS_V2, GET_ADDR_SPACE_TYPE with RESERVE_ON_UNMAP,
  GSP_GET_FEATURES, and the CPU mappings of the USERMODE doorbell (WRITE_ONLY) and the RUSD page (READ_ONLY), both
  with RESERVE_ON_UNMAP and sent to RM as the reviewed requests.
- Still refused and tolerated by cuInit: the opaque BINAPI control 0x20810108 (GSP passthrough, no reviewed layout),
  GET_GPU_FABRIC_PROBE_INFO and GET_SKYLINE_INFO (NVLink fabric and MIG, absent on this card).
- Where it stops now: cuInit allocates `FERMI_VASPACE_A` with `IS_EXTERNALLY_OWNED | ENABLE_PAGE_FAULTING` (0x48) and
  base 0x1000. That is the UVM-owned, replayable-fault address space: it needs UVM_REGISTER_GPU and
  UVM_REGISTER_GPU_VASPACE plus fault servicing (U2 to U4). It stays refused until that exists; turning page faulting on
  without a fault handler would leave GPU faults unserviced.
- Guard: WindowServer unchanged, all 30 NVRM/NVAccel fault counters unchanged (Xid 0) on every run.
- One attempt panicked at 74 s on an NVMe flush timeout of the system SSD; the same panic happened on 2026-12-01 in a
  normal boot, before any of this work, so it is not counted against the test build.

## Rules that hold

- Do not load the kexts without Isaac's explicit approval for that step. Building them does not need it.
- Never fake a UVM answer, a GPU registration or a mapping. A status reaches the guest only from the kext, and the kext
  only answers what it really did.
- Do not patch NVIDIA's libraries. Patch 621 is an additive RM source patch: no existing path calls it.
- Do not touch WindowServer. The UVM kext matches only NVRM, in its own category, and makes no RM call until a process
  registers a GPU.
- Check the NVRM/Xid counters and WindowServer before and after every physical run.

## Checks

- `native/tests/test_uvm_fd.c` (in `native/tests/test_abi_runtime.sh`) uses a recording transport to check:
  - ENODEV when there is no kext
  - open flags, and an open whose connection cannot be bound is closed and fails
  - each connection bound to its kext number
  - pass-through with the guest's own address and nvidia-uvm's return value as the errno
  - the `uvmFd` rewrite in a copy, on the caller's connection, with -1 for a non-UVM descriptor
  - dup, dup2 and close sharing and releasing one connection
  - fork refused while a descriptor is open
- the reference driver `tools/test_nvrm_uvm_ops.py` checks:
  - the generated list against `rm-gpu-ops.h`
  - that the client check runs before the RM call
  - the sleep gate on every operation
  - that NVGUVM never calls the RM directly
