# xnu-nvg

Pila propia de controladores NVIDIA para macOS Intel (x86_64, OpenCore) sobre una RTX 5050 (Blackwell, GB207):
el driver propietario de NVIDIA 620.70.06 —RM, NVKMS, nvidia-uvm, ICD Vulkan, libcuda y NGX/DLSS— ejecutado en
macOS a través de una capa XNU propia y de un runtime ELF/glibc propio, con Metal traducido por AIR → NVVM → el
compilador de NVIDIA. El objetivo es el máximo rendimiento en juegos con el driver propietario y sin depender de
NullMoth.

**Estado de `main`: [docs/ESTADO-MAIN.md](docs/ESTADO-MAIN.md).** Plan para ver el escritorio acelerado en el monitor: [docs/PLAN-ESCRITORIO.md](docs/PLAN-ESCRITORIO.md). Ese documento dice qué está aquí, qué se validó en
la tarjeta, cómo se activa cada pieza y qué quedó fuera y por qué. El historial de stages 0.1–144 está en
[docs/HISTORIAL-STAGES.md](docs/HISTORIAL-STAGES.md).

## Etapa 1: independencia del código

La rama de trabajo `chatgpt/independence-stage1` elimina las dependencias operativas del fork antes de compilar o probar. Véase [docs/INDEPENDENCIA-ETAPAS.md](docs/INDEPENDENCIA-ETAPAS.md). Los resultados siguientes son históricos, no validación de esta rama.

## Etapa 2: entorno y compilación

Preparación reproducible y compilación CPU-only en Intel macOS:

```sh
bash tools/build-independent.sh all --install-tools
```

Desde un Mac limpio, instala primero las Apple Command Line Tools con `xcode-select --install`, clona esta rama y ejecuta ese comando. En Intel, instala MacPorts para tu versión de macOS antes de ejecutar el bootstrap; el script prepara las herramientas restantes mediante MacPorts. Detalles: [docs/BUILD-INDEPENDIENTE.md](docs/BUILD-INDEPENDIENTE.md).

El flujo descarga/pinea OGKM 620.70.06 y Vulkan-Headers v1.4.370, prepara las bibliotecas NVIDIA verificadas y compila
NVGRM+NVGUVM, NVGDisplay, NVGFramebuffer, NVGAccelerator, NVGAControl, Vulkan propietario, AIR → NVVM y NVGMetal. No ejecuta pruebas,
no carga ni instala kexts y no modifica EFI/USB. Detalles: [docs/BUILD-INDEPENDIENTE.md](docs/BUILD-INDEPENDIENTE.md).

## Qué funciona (validado en la RTX 5050)

Dos entornos de arranque:
- **Arranque normal:** el kext del fork de NullMoth maneja la GPU. Es el de uso diario y la recuperación.
- **Arranque K1:** desde una memoria USB aparte, con nuestro propio kernel (RM oficial 620.70.06 sin modificar más la
  capa XNU de este repositorio). Sin la memoria vuelve el arranque normal; nada de K1 se instala en el disco del
  sistema salvo los kexts del auxKC que Isaac instala a mano.

| pieza | dónde | validación |
|---|---|---|
| ICD Vulkan propietario (Vulkan 1.4) sobre el backend propio | normal y K1 | 9/9 escenas 3D verificadas píxel a píxel, 100 ciclos de VkDevice |
| Backend Metal propietario, zero-copy de IOSurface, sparse tier 1 | normal | MetalTest (Stage 145), sparse4-extra 4 PASS / 0 FAIL |
| Compilador AIR → NVVM → S3 en proceso (sin SPIR-V) y caché de claves | normal y K1 | pb39k2 4/4, rondas S3 PASS en NVGRM, caché tras reinicio |
| NVGRM: RM oficial 620.70.06 como kext de XNU (`kernel/`) | K1 | escalera L1–R8 PASS, 0 Xid (11.º y 12.º arranque) |
| NVGDisplay: NVKMS oficial 620.70.06 sin modificar | K1 | 7 conectores como el DCB, EDID, 1920×1080 |
| NVGFramebuffer: IOFramebuffer sobre la KAPI de NVKMS | K1 | imagen, EDID, modos 60/99,65 Hz y 720p, hotplug |
| NVGAControl (A3a): backend RM de NVGAccelerator | K1 | selftest 40 y 200 MiB, 0 fallos |
| nvidia-uvm oficial dentro de NVGRM | K1 | U1–U5 ret 0, registra la RTX 5050 |
| CUDA por PTX, ray query, `VK_KHR_ray_tracing_pipeline`, NVML propia | normal y K1 | PTX 1024/1024, regresión k1all2 rc 0 |
| NGX: DLSS SR, DLAA, RR, FG y MFG | normal y K1 | sonda PASS; fuga del actualizador cerrada (fds 32/32/32) |
| Latencia submit → fence en NVGRM | K1 | p90 de 10,17 a 0,037 ms |
| NVG-MTL: NVGMetal (sync, cómputo, texturas, render, ICB, composición) | K1 | 15.º: 37/37, 20/20, 82/82 + 190/190, 231/231, 39/39, 1733/1738 |
| NVG-ACC: copy engine de NVGAccelerator 0.5.7 | K1 | `nvga_ctl all` etapa ce PASS (14.º y 15.º) |
| NVG-FBR: reposo y despertar de pantalla | K1 | head apagado en doze y encendido al despertar |

Nombres cortos en la documentación: NVG-RMP (NVGRM), NVG-DSP (NVGDisplay), NVG-FBR (NVGFramebuffer), NVG-ACC
(NVGAccelerator), NVG-MTL (NVGMetal) y NVG-AIR (AIR → NVVM → S3).

Lo que **todavía no** funciona: escritorio acelerado completo (WindowServer sobre NVG-ACC tras relogin, F4, pendiente del 16.º K1),
el contexto primario de CUDA en NVGRM (`cuDevicePrimaryCtxRetain` da 304) y juegos medidos con nuestra pila.

## Estructura

| ruta | qué |
|---|---|
| `native/` | runtime ELF/glibc para macOS (`libnvg_abi`), backend RM (`vfd.c`), adaptadores RMT (`rmt_fable.c` para NullMoth, `rmt_xnvg.c` para NVGRM), fachada en proceso del ICD |
| `metal/` | NVGMetal: contrato, núcleo `metal/core` (reglas, sparse), capacidades, diseño ASTC/sparse/tile |
| `research/nvvm_graphics/` | air2nvvm y libair2nvvm (AIR → NVVM), GLVC, S3/pipeline binaries, sondas pb* |
| `kernel/xnu`, `kernel/k0c`, `kernel/k1` | NVGRM: capa XNU del RM, RM como Mach-O, kext K1 y la escalera física |
| `kernel/display` | NVGDisplay (NVKMS oficial sobre XNU) |
| `kernel/nvgfb` | NVGFramebuffer |
| `kernel/accel` | NVGAccelerator (A0–A3a) |
| `kernel/uvm` | ukc (capa Linux propia, Apache-2.0) y nvidia-uvm dentro de NVGRM |
| `s145/`, `s146/`, `s148/` | runners de MetalTest, CUDA/UVM, NGX, latencia de fences |
| `docs/` | ABI, stages y estado |

## Pruebas

Las pruebas de host corren en la CI (`.github/workflows/host-tests.yml`) en Linux, sin GPU: pruebas Python, runtime
ABI, núcleo de NVGMetal, NVGA (núcleo, RM y vtables), NVGFB contra las cabeceras KAPI oficiales, ukc con ASan/UBSan,
la puerta de enlace de nvidia-uvm y la conformidad de la capa XNU contra el RM real como Mach-O. Lo que necesita la
tarjeta se valida en el Mac con los runners de `s145/`, `s148/` y `kernel/k1/` y queda anotado en los documentos de
cada componente.

## Reglas del proyecto

- Nunca simular GPU, RM, fences ni extensiones; nunca quitar validaciones; nunca anunciar capacidades que no existen.
- No parchear librerías de NVIDIA ni modificar WindowServer.
- Nada se da por operativo sin validación física; lo experimental va detrás de un selector y apagado por defecto.
- No se distribuye ningún binario de NVIDIA ni ninguno que enlace código de NVIDIA. El paquete 620.70.06 se descarga
  y se extrae localmente (`prepare_driver.py`); el código abierto de NVIDIA (open-gpu-kernel-modules, MIT) se clona
  en la etiqueta 620.70.06 cuando hace falta.
- Preferencia de licencia Apache-2.0; no se copia código GPL.
