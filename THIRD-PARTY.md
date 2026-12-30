# Componentes externos

| Componente | Versión | Origen | SHA-256 o commit | Licencia | Cómo llega |
|---|---|---|---|---|---|
| Driver NVIDIA (bibliotecas y firmware GSP) | 620.85.02 | <https://download.nvidia.com/XFree86/Linux-x86_64/620.85.02/NVIDIA-Linux-x86_64-620.85.02.run> | `7e4d8a1e690ca3d4b9bd5650d19450b864ef970eb4d0a8b3a74dfcb84395e534` | NVIDIA Driver License Agreement | No va en el paquete; lo saca el Mac del usuario |
| Bibliotecas DLSS (`libnvidia-ngx-dlss`, `dlssd`, `dlssg`) | 310.9.16 | <https://github.com/NVIDIA/DLSS> (`tools/dlss.sh`) | commit `9981c6350dc58c0ce21f024fd65e31e851c31689`; SHA-256 en `tools/dlss.sh` | NVIDIA RTX SDKs License (propietaria) | No van en el paquete; se descargan al compilar e instalar |
| DLSS SDK (`libnvsdk_ngx.a`) | 310.9.16 | idem | idem | idem | Solo se enlaza en `native/ngx` (`libnvg_ngx_probe.so`), compilado aparte. No distribuir ese binario hasta que responda el abogado |
| open-gpu-kernel-modules | 620.85.02 | <https://github.com/NVIDIA/open-gpu-kernel-modules> | etiqueta `620.85.02` | MIT / GPL-2.0 (`LICENSES/NVIDIA-open-gpu-kernel-modules-COPYING.txt`) | Kexts compilados en el paquete |
| AMFIAnchor | 0.1.2 | <https://github.com/b00t0x/AMFIAnchor/releases/download/0.1.2/AMFIAnchor-0.1.2-RELEASE.zip> | `7c4f416bf97e599cf9fe85347ad55a3c454e0eb9944a439a1b04ad16e8beb8bd` | BSD-3-Clause (`LICENSES/AMFIAnchor-BSD-3-Clause.txt`) | Binario en el paquete |
| Vulkan-Loader (Khronos) | v1.4.370 | <https://github.com/KhronosGroup/Vulkan-Loader> | etiqueta `v1.4.370` | Apache-2.0 (`LICENSES/Vulkan-Loader-LICENSE.txt`) | Compilado en el paquete |
| LLVM | 20.1.8 (conda-forge) | `tools/toolchain.sh` | fijado en el script | Apache-2.0 WITH LLVM-exception (`LICENSES/LLVM-LICENSE.txt`) | Enlazado en air2nvvm |
| zstd | la de `tools/toolchain.sh` | <https://github.com/facebook/zstd> | — | BSD-3-Clause (`LICENSES/zstd-BSD-3-Clause.txt`) | Enlazado en `nvg_unzstd` |
| VoodooHDA | commit `d9e642d033812f2200050d5a67a940e3285bd415` | <https://github.com/CloverHackyColor/VoodooHDA> (`kernel/audio/voodoohda/build.sh`) | idem | BSD-2-Clause, con código de FreeBSD (BSD-2-Clause) y de muestra de Apple (`hda/LICENSE` del paquete) | `VoodooHDA.kext` en el paquete, programa aparte |
| IOAudioFamily y AppleAudioClip de Apple | los del commit de VoodooHDA | dentro de VoodooHDA | idem | APSL 1.1, usada como 2.0 (su §7) (`LICENSES/APSL-1.1.txt`, `APSL-2.0.txt`) | Compilado dentro de `VoodooHDA.kext` |
| Tablas de pines de AppleALC | las del commit de VoodooHDA | <https://github.com/acidanthera/AppleALC> | idem | BSD-3-Clause (`LICENSES/AppleALC-BSD-3-Clause.txt`) | Compilado dentro de `VoodooHDA.kext` |
| MacKernelSDK | commit `3f750085caa17ec3a7880f11c11bf4f48cd6a164` | <https://github.com/acidanthera/MacKernelSDK> | idem | Las de sus cabeceras y bibliotecas | Solo para compilar `VoodooHDA.kext` |
| Cabeceras de Optical Flow (`nvOpticalFlowCommon.h`, `nvOpticalFlowCuda.h`) | API 2.0 | <https://github.com/NVIDIA/NVIDIAOpticalFlowSDK> | commit `edb50da3cf849840d680249aa6dbef248ebce2ca` | BSD-3-Clause (`LICENSES/NVIDIAOpticalFlowSDK-BSD-3-Clause.txt`) | Solo para la prueba de GPU (`native/cuda/third_party/nvof`); no van en el paquete |
| nvdriver (pruebas de CUDA adaptadas) | commit `a91d49e4` | <https://github.com/nvdriver/nvdriver> (`tools/`) | idem | MIT (`LICENSES/nvdriver-MIT.txt`) | Partes de `native/cuda/cuda_dylib_fault.c` y `cuda_dylib_paridad.c`; solo para pruebas, no van en el paquete |
| anime.js | 5.1.0 | `site/vendor/` | — | MIT | Solo la web |

Los headers de Vulkan y el toolkit de CUDA/OptiX se usan para compilar o probar y no van en el paquete.
