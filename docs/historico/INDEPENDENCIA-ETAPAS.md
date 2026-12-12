# Independencia — tres etapas, en orden

Decisión del propietario, 2026-12-08: cerrar las dependencias y funciones de producción antes de considerar la etapa completa; compilación y pruebas son puertas separadas, y CI no demuestra independencia. El registro por etapa abajo conserva lo que se conocía al escribirla; las líneas que dicen “sin pruebas” son históricas.

## Medición vigente — 2026-12-10 (actualizada)

- Rama local y GitHub: `chatgpt/independence-stage1`, commit `556111f`; `main` no se modificó.
- Build independiente de todos los componentes: PASS. K1 `prepare`: PASS (herramientas de usuario, sin tocar EFI/USB); el firmware aún no está instalado en la ruta K1.
- Host Darwin: NVGFramebuffer 452/452; NVGA RM 128/128, CE 3405/3405, VA 34/34 y perf 114/114; núcleo NVGAccelerator 247/247 y suite completa de acelerador PASS; NVGMetal core 3195 checks PASS. `kernel/accel/host/run_host.sh` también pasó los bloques de eventos, presentación, planificador de blits, locks, caché, pixel conversion, geometría, RMC, perf y framebuffer registration, con sanitizadores donde los configura el runner.
- Los harnesses XNU/UKC de Linux no compilan en Darwin (`sched_getcpu`/`gettid`); NVGDisplay host harness encuentra ensamblador GNU no aceptado por Apple clang. Las pruebas Vulkan runtime se omiten por falta de loader/headers. Ninguno es resultado de GPU física.
- La ruta de producción de NVGMetal retiró sus includes de `metal/reuse-own` para presentación, geometría de IOSurface y caché de bindings; ahora usa helpers propios `nvg_*`. El inventario sigue abierto: archivos de comparación y referencias documentales antiguas permanecen y no se consideran dependencias productivas sin una auditoría transitiva.
- En esta máquina no existe `/Users/ike/xnu-nvg-lab` ni `~/xnu-nvg-lab`; no se usaron rutas previas como si existieran. `main` sigue intacta.
- No hay validación física independiente: el arranque actual sigue usando argumentos heredados y el firmware K1 no está preparado en la ruta validada. No se cargaron/instalaron kexts, ni se tocó EFI/USB, ni se reinició.

Estos resultados miden pruebas concretas, no cobertura porcentual ni cumplimiento total de la etapa 1.

La puntuación acotada de independencia respecto de la referencia por bundle de kext se midió como 20/20 comprobaciones estáticas/build. El alcance y la matriz están en [INDEPENDENCIA-KEXT.md](INDEPENDENCIA-KEXT.md); no equivalen a validación física ni a porcentaje de funciones implementadas.

## K1-38: cierre de dependencias directas

- El runtime de producción elige exclusivamente NVGRM (`xnvg-v1`). Sin servicio propio devuelve ENODEV; no abre NVRM de la referencia. NVGAccelerator es el único transporte de superficies.
- Se mueve la comprobación compartida de escapes a rmt_table.c, no se debilita la lista permitida. El adaptador histórico permanece para comparación, pero no se enlaza con libnvg_abi. La sonda UVM tampoco lo enlaza.
- Las cabeceras Vulkan se buscan en vendor-local/Vulkan-Headers/include (o NVG_VULKAN_INCLUDE explícito). En la etapa de compilación deberán obtenerse del proyecto oficial Khronos Vulkan-Headers; este cambio no descarga ni fija todavía una versión. No se necesita el árbol Mesa de la referencia para estas rutas.
- La sonda UVM usa vendor-local/ogkm620 salvo argumento explícito. NVIDIA RM/NVKMS/OGKM, herramientas Apple y Vulkan-Headers son dependencias externas legítimas, no reference driver.

## Puerta de salida de etapa 1 (auditoría estática, sin afirmar que funciona)

| Área | Pendiente |
|---|---|
| Producción y distribución | Inventario transitivo completo de fuentes, bibliotecas, recursos, scripts de instalación, firmware y NGX/DLSS; excluir referencias de comparación del paquete; resolver todas las rutas que aún apunten a la referencia/la referencia. |
| NVGFramebuffer | Revisar publicación temprana, modos y EDID estables, hotplug y terminación, múltiples heads, cursor, DPMS, vida de memoria/aperture, vblank y flip. |
| NVGAccelerator | Cerrar slots necesarios de la familia, registro/terminación de pipes y propiedad DMA, coherencia IOSurface, semáforos, revocación y page-off; reutilizar código propio cuando sea compatible. |
| NVGMetal | Completar contratos de composición y SPI, texturas/argumentos/pipelines, sincronización, presentación y recuperación; integrar el módulo MIT de presentación donde aporte y no duplique colas. |
| AIR/NVVM | Inventario de operaciones/etapas gráficas y shaders pendientes, eliminar rutas productivas a traductores externos. |
| Opcionales | Distinguir CUDA, NVML, MetalFX/NGX, GL/WSI y vídeo implementados de funciones sin cobertura; no anunciarlas sin implementación. |
| Procedencia | Registrar fuente y licencia por módulo; conservar avisos y no copiar código heredado incompatible. |

Etapa 1 termina únicamente cuando todas las dependencias requeridas y funciones objetivo estén implementadas y el inventario no contenga bloqueantes. La paridad real y el rendimiento se demostrarán en etapa 3, no por un porcentaje de líneas. La etapa 2 será compilación y resolución de errores de enlace; la etapa 3 será host y GPU, arranque aislado, escritorio y juegos.

K1-38 tuvo compilación y pruebas host en la sesión del 2026-12-10; consultar la medición vigente arriba. No afirmar cierre total mientras queden dependencias transitivas o checks fallidos.

## K1-39: no mixed graphics publication or old runtime

- NVGAccelerator no longer accepts the reference driver Metal plugin or NVKZinkGLDriver in its publication selectors. Apple OpenGL over NVGMetal is the sole existing independent GL path; accelerated GL over the proprietary ICD remains a separate implementation gap. The nvzink switch is no longer consulted by NVGA.
- The control tool accepts and checks only these independent selections. Old comparison tests that expect the reference driver selection will need revision in the later test stage.
- The facade and ABI carry versioned independent-transport markers; NGI rejects an old facade before requesting its identity, and the facade rejects an old ABI before starting RM. NGI now reports xnvg-v1 rather than legacy-v0. This is a compatibility guard, not cryptographic attestation.
- No compilation or tests executed; other comparison tools and nonproduction reference source are not removed yet.

## K1-40: framebuffer target only and transactional allocation

- The production framebuffer no longer contains the reference driver provider ABI, nvDisplayPointers path, or bridge build target. NVGDisplayDevice and official KAPI are the sole provider. Historical comparison utilities are not part of production.
- Allocate a candidate scanout, commit its modeset, then release the previous allocation. On rejected commit, release only the candidate and keep the previous core state. The IOKit path attempts to republish a former home aperture after failure. Refuse switching a still-active head in the single-head core; genuine multi-head support remains outstanding. Mapping lifetime across WindowServer clients, hardware commit semantics and error recovery are not established by source review.
- No build or test run. Old bridge-specific instructions and test fixtures still require an inventory and later revision.

## K1-41 — NVGAccelerator: resource bounds and DMA coherency

Source review / implementation only. Functions revised: plane_geometry, ensure_vram, request_size, pageoff, po_sys_current, pageoff_bound and nvga_ws_plane_ok. Explicit bounds on geometry, exact multi-plane system ranges, overflow-safe budget and allocation accounting, and rejection of outstanding GPU writes on CPU page-off rather than forcing DMA and marking stale contents valid. The underlying hold expiry/revocation policy still needs a full redesign; this change does not claim every fence or lifetime is safe. The existing 2D blit path is native RM/copy engine, not NVK. Legacy copyFromBuffer falls back to Apple's CPU path by documented ABI; copyToBuffer and unknown slot 333 remain unresolved, not counted as implemented. No tests or compilation in stage 1; old forced-copy test expectations must be updated during the appropriate stage.

## K1-42 — NVGA/NVGMetal: ownership and completion contract

Revised hold cancellation, expiry, task close, readiness, CPU-write gating, scanout readiness, cache unbind and Vulkan submission bookkeeping. Deadlines log but do not retire holds. Armed cancellation requires the actual RM semaphore value. Unarmed v1 holds still use explicit successful completion or pre-submit cancellation. A command buffer that has attempted vkQueueSubmit2 and ends with an error does not cancel its holds. Foreign writer timeout or unavailable state, hold refusal and DIRTY refusal now fail Metal submission. Cache detach defers retirement while grants, scanout or holds remain and prevents rebinding old backing. A detached plane is swept when a later existing sweep runs; no new recovery worker yet. Teardown at accelerator stop remains a separate unresolved contract requiring RM quiescence; v2 hardware timeline export and atomic cross-process read/write acquisition remain outstanding. No tests or compilation performed; old timeout and permissive-refusal expectations need revision later.

## K1-43 — native RM blit lifetime and independent publication

Pin the destination RM allocation across source residency resolution (internal budget eviction can invalidate a handle even under one family lock), with explicit unpin on all post-acquisition paths. Remove inherited foreign GL and Metal plugin names and validate all requested plugin values before mutation. Reject invalid framebuffer apply/light arguments before dereferencing the device. Source changes only; unresolved modeset commit rollback, recovery and full fence/ABI coverage remain. No builds or tests.

## K1-44 — native surface retirement and producer ownership

Reap detached caches on the existing publisher work loop, retire completed holds during VRAM eviction, refuse page-on across outstanding producers, serialize foreign writer hold allocation under the family lock, clear refused surface-state records, and publish cache-current only after successful requests. Record CPU seeds at successful acquisition rather than after releasing the family lock. Same-task independent queues, cross-process reader acquisition, verified RM recovery and stop remain unresolved. This is stage-1 source work, not a hardware result.

## K1-45 — Metal texture acceleration over the native proprietary Vulkan ICD

Revised image and buffer-image transfer encoding: explicit usage guards, depth/stencil aspect separation, overlapping same-image view rejection, dimension/format checks, bounds-safe pitch and staging size arithmetic, cube layer count validation and safe mip shifts. All transfer operations still dispatch directly through the runtime Vulkan table, with no NVK or Mesa dependency introduced. This is source implementation only; texture atomics, GPU-encoded indirect command buffers, shader compiler coverage and cross-process read acquisition remain pending. No build or tests.

## K1-46 — native Vulkan render capability and resolve encoding

Replace the hardcoded vertex format exclusion with vkGetPhysicalDeviceFormatProperties on the actual ICD, check vertex attribute limits and overflow-safe ranges, query depth/stencil resolve capabilities via vkGetPhysicalDeviceProperties2, implement Min/Max depth resolve when supported and validate combined depth/stencil resolves, prepare deferred Unknown store resolves, and map attachment/resolve hazard uses through the texture view's root coordinates. No build or tests. Visibility queries, depth-resolved stencil sample selection, GPU ICB and broader AIR coverage remain pending.

## K1-47 — native GPU occlusion query counting

Add precise occlusion query capability negotiation, Vulkan query pool creation and lifetime, GPU-side query reset/begin/end/copy to a retained Metal visibility buffer, and transfer hazard registration. Supports distinct 64-bit Counting result offsets per render pass, explicitly rejects Boolean, repeated offset accumulation and active queries crossing a segment barrier. Query pools are owned by the command buffer until retirement. No tests or build. Boolean normalization, accumulation and shader atomics/ICB/AIR coverage remain pending.

## K1-48 — parallel native kext source pass

NVGRM: owner-task enforcement on RMT scalar methods, range overflow guards and single-owner close. NVGUVM: single-owner connection close, validate scalar pointers, checked physical/DMA range arithmetic and coherent mask fallback. NVGDisplay: validate service publication, gate native KAPI table access on readiness, clear memory-handle output on failure. NVGFramebuffer: checked detailed timings, EDID indexing and pattern pitch. NVGAccelerator: undo incorrect fixed VA mapping with its original RM DMA object rather than deriving a window from the wrong address; accurate rollback statistics. All changes remain source-only. Full device teardown/recovery and concurrent publication/withdrawal, hardware timings, DMA and VA mapping contracts require later validation. No builds or tests.

## K1-49 — native mapping and interrupt lifecycle

Parallel source pass: RMT map fallback returns its real failure; UVM descriptor binding has an atomic reservation and DMA unmap/free validates range and CPU/bus identity; NVGDisplay releases failed console ownership allocations; NVGFramebuffer snapshots VBL callback state under a lock and retains its target during delivery; NVGAccelerator propagates fixed-VA unmap errors, avoids redundant remapping and preserves old mappings on failed replacement; NVGMetal guards buffer address and overlapping Vulkan copy encoding. Remaining: system-memory GPU VA mappings, full DMA mapping alias tracking, console device hot-removal, visibility accumulation and AIR/ICB. No build/tests.

## Preparación de etapa 2 — entorno y compilación

Se incorpora `tools/build-independent.sh` como orquestador único. Fija OGKM 620.70.06 y Vulkan-Headers v1.4.370,
extrae el paquete NVIDIA 620.70.06 mediante el extractor con SHA-256 y compila en orden NVGRM+NVGUVM, NVGDisplay,
NVGFramebuffer, NVGAccelerator, runtime Vulkan, AIR → NVVM y NVGMetal. K0c genera sus fuentes auxiliares dentro de
su directorio de salida y no ensucia el checkout de OGKM.

Los constructores ABI, NVML, NGI y AIR admiten `NVG_BUILD_ONLY=1` para no ejecutar pruebas durante la fase 2.
Los wrappers K1-30 y K1-32 delegan en el nuevo orquestador. El bundle de NVGMetal se empaqueta solo cuando existen
todos los layouts medidos requeridos.

**Estado:** scripts y entorno preparados; esta actualización no afirma que el Mac haya compilado los artefactos.
La compilación se ejecuta localmente con `bash tools/build-independent.sh all`. No se instalan kexts ni se toca EFI/USB.
