# Cobertura funcional frente a Fable

Medición de cobertura por familias funcionales, con estado sustentado en el árbol de trabajo de `xnu-nvg` (`chatgpt/independence-stage1`) y comparación de solo lectura contra `TheFormidable/nvidia-macos-driver` rama `fable`, commit `7ae653dbff8efc919f5f09c115683eba42e2ce5b` (README release 2 / 3.0.20). La referencia declara una sola máquina de prueba: Ryzen 5 5500 + RTX 5050, macOS 26.7.3. Sus afirmaciones no son evidencia de xnu-nvg.

## Cómo leer la matriz

- **Código**: existe una ruta propia identificable en xnu-nvg. Esto no afirma compatibilidad completa.
- **Host/build**: hay compilación y/o pruebas CPU registradas en esta rama. No demuestra ejecución en la GPU.
- **Hardware**: solo se marca cuando existe una prueba física trazable de esta reconstrucción. Actualmente no hay pruebas físicas independientes del escritorio K1.
- “Parcial” y “pendiente” significan que la cobertura de función del fork todavía no está igualada. No se calculan porcentajes: las áreas no tienen denominadores homogéneos y los resultados de host no miden API coverage.

## Matriz

| Familia anunciada por Fable | Cobertura propia en xnu-nvg | Evidencia y faltante concreto |
|---|---|---|
| Metal compute y escritorio | **Parcial — código + host; hardware no** | NVGMetal, AIR→NVVM→compilador NVIDIA y ejecución Vulkan propia están en `metal/`, `research/nvvm_graphics/` y `native/`. Host: núcleo Metal 3195 checks; build independiente completo. Sigue pendiente abrir pipelines y comprobar el escritorio/aceleración en K1. No hay Metal 4 equivalente completo. |
| Metal 4 (Fable reporta 161 definiciones de métodos en `NVMTLMetal4.m`) | **Parcial inicial — compilación; no anunciada** | xnu-nvg implementa `MTL4CommandAllocator` y `MTL4ArgumentTable`, sus factories, límites y setters de recursos/direcciones en `metal/frontal/NVGMTLMetal4.m`. La tabla aún no se consume desde un encoder MTL4. El bundle frontal compila sin warnings; 336.830 checks de capacidades mantienen `supportsFamily:Metal4` en `NO`. Faltan cola, command buffer, encoders y compiler; runtime Metal 4 sin validar. Las 161 son definiciones Objective-C de Fable, no un conteo validado de APIs públicas. |
| Texturas, render y sincronización Metal | **Parcial — código + host; hardware no** | Hay paquetes de texturas, render, heap/argument buffers, presentación y sync en `metal/core`, `metal/frontal` y `metal/docs`; parte de la suite host valida reglas/serialización. Persisten capacidades explícitamente rechazadas o condicionadas a sonda RTX: ICB, ciertas APIs de función, shared events y rutas de presentación/coherencia. |
| Constantes de función AIR | **Parcial; escalares y vectores fijos implementados y probados en AIR real** | `air2nvvm.cpp` pliega escalares y vectores fijos mediante `--fc`; estructuras y arreglos siguen rechazados. La prueba nueva compila AIR con Apple's Metal compiler y verifica que un vector ordenado, otro reordenado y el scalar splat producen GLVC distintos. Falta constatar la ruta de pipeline en GPU. |
| OpenGL acelerado con Zink/NVK | **Pendiente** | xnu-nvg excluye NVK/NAK de producción. Su OpenGL de Apple puede usar NVGMetal, pero eso no implementa la ruta Zink de Fable ni da compatibilidad de GL acelerado para apps. Habría que diseñar/probar una ruta propia compatible con el backend oficial; no se portará NVK/NAK. |
| Vulkan para aplicaciones | **Parcial — código/build; ejecución hardware no** | Runtime ICD propio sobre bibliotecas NVIDIA oficiales, sin MoltenVK/NVK. Hay cobertura de capacidades y pruebas CPU; pruebas del loader Vulkan se omiten en el host actual por falta de headers/loader. Faltan despacho físico y corpus de conformidad de apps. |
| Colas, fences, recuperación de canal y uploads asíncronos | **Parcial — código + host; hardware no** | NVGRM/NVGAccelerator/NVGMetal propios cubren colas, fences, buffers y varias reglas de recuperación. Harnesses host pasan, pero no prueban semáforos/fault recovery reales bajo carga de GPU ni equivalencia con los escenarios de Fable. |
| ZCULL y write-combining/PAT | **Parcial / hardware no** | Hay soporte/investigación en el runtime y medición de PAT en el roadmap; falta una prueba de ZCULL y una medición reproducible de upload/CPU en K1. |
| DLSS / MetalFX / Frame Generation | **Parcial — experimental** | Existe integración NGX/DLSS y pruebas históricas en otras configuraciones/stages; en esta reconstrucción independiente el puente MetalFX→NGX y la ruta RTX requieren validación. No se cuenta como paridad funcional hasta repetir en la rama y hardware objetivo. |
| Screen sharing y capturas de WindowServer | **Parcial — código/host** | Hay ABI y código de superficies/captura en NVGAccelerator y módulos Metal propios; falta validar el flujo completo con WindowServer y aplicaciones reales en K1 y medir esperas. |
| Monitoring, NVML y políticas de energía | **Parcial — código/host** | Hay `libnvg_nvml` y módulos de telemetría; app NVMetrics y controles de ventilador no son parte de xnu-nvg. Boost, sleep con VRAM retenida y caché GPU requieren pruebas por hardware; las herramientas de instalación/monitorización separadas de Fable no cuentan como código de driver. |
| VideoToolbox encode/decode | **Pendiente de paridad demostrada** | El proyecto documenta módulos de vídeo opcionales/runtime y dependencias Vulkan, pero no hay en esta medición una ruta VideoToolbox encode/decode integrada y validada en xnu-nvg. Debe tratarse como brecha hasta demostrar sesiones reales; VP9/AV1 de RTX 50 conserva la limitación indicada por Fable. |
| Soporte de macOS 10.7–14 | **Fuera del alcance validado actual** | La reconstrucción y build de esta rama se centra en el macOS del host K1 actual. No se verificaron SDK, ABI ni arranques antiguos. Fable también declara que sus kits antiguos no han corrido en una tarjeta. |
| CUDA | **Sin paridad; no se atribuye a Fable** | Fable declara expresamente que no ofrece CUDA. xnu-nvg tiene trabajo propio de CUDA/UVM en etapas separadas, pero no es requisito para igualar una función que Fable no ofrece. |

## Prioridad de cierre

1. Completar una tabla selector por selector de Metal 4 y separar wrappers triviales de funciones que exigen nuevos comandos/sync.
2. Cerrar y probar Metal base en K1: pipeline, textura, render, presentación, fences y recuperación; publicar solo capacidades que pasan la sonda.
3. Cerrar ejecución real de Vulkan ICD y ampliar el corpus de shaders, render y presentación.
4. Diseñar la brecha de OpenGL acelerado respetando la prohibición de NVK/NAK en producción.
5. Probar captura/WindowServer, NGX/MetalFX, telemetría/energía y vídeo como flujos de extremo a extremo; declarar incompatibilidades de hardware donde corresponda.
6. Separar soporte por versión de macOS y por GPU; no extrapolar el único host que Fable reporta.

La rama `fable` se mantiene como referencia de requisitos y evidencia publicada. No se incorpora su código, NullMoth, Mesa NVK ni NAK al runtime de producción.
