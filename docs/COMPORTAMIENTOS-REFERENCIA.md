# Comportamientos del driver de referencia que faltan en xnu-nvg (lectura completa 1.x–3.x, 17-dic-2026)

> **Nota (24-dic-2026):** la refactorización movió ficheros. `air2nvvm.cpp` está en `shader/nvvm_graphics/air2nvvm/src/`, las carpetas `s145`–`s148` se retiraron (lo vivo en `native/ngx/`, `native/inproc/cubin/`, `tools/cuinit/`) y las sondas Python de la raíz se borraron. Las rutas antiguas que siguen aquí son historia.

**Propósito.** `AUDITORIA-REFERENCIA.md` leyó solo la 3.0 en adelante. Esta lista cubre **todo** el historial público del
driver de referencia (1.x, 2.x y 3.x), más el diff de selectores Objective-C de su plugin Metal y el de familias de
intrínsecos AIR de su traductor, y lo cruza con lo nuestro. Una fila = un comportamiento observable (qué app fallaba, qué
API o intrínseco intervenía, qué se esperaba), con la sonda que lo demostraría y su estado en `claude/nvga-24H241`.

**Sala limpia.** El driver de referencia tiene licencia PolyForm-Noncommercial. Aquí no hay código suyo, ni pseudocódigo,
ni nombres de sus ficheros, funciones, variables o interruptores: solo comportamiento observable y nombres públicos de
Apple (selectores Metal, intrínsecos AIR, claves IOKit), de Vulkan o de NVIDIA. Los arreglos se describen como
comportamiento general de la API; la app solo aparece como evidencia en la columna "App(s)". Lo que la referencia
"anuncia" sin que nuestro hardware o el driver propietario lo tenga, o lo que resuelve con respuestas falseadas por app,
va como "no aplica".

**Referencia leída:** commit `680aeb08247197aa05c7f380f4ff59189a7bc4ef` (rama principal; misma que usó la auditoría).
**Lo nuestro:** `claude/nvga-24H241` en `a31dad0`.

## Método y números

1. **Registro de cambios completo** (un solo fichero, 967 líneas). Entradas (viñetas) por versión, contadas por la
   cabecera de versión:

   | Serie | Entradas |
   |---|---|
   | 1.x (1.0.x – 1.15.0) | 84 |
   | 2.x (2.0.0 – 2.9) | 379 |
   | 3.x (3.0 – 3.4.1) | 83 |
   | "Unreleased" | 1 |
   | **Total** | **547** |

   No hizo falta otra rama ni fork: la rama principal trae 1.x y 2.x completas. De las 547, unas 250 describen
   comportamiento de Metal, shaders, pantalla, aceleración, vídeo, GL o sueño; el resto es instalador, apps de
   instalación, firmware de terceros, otro hardware o NVK/Mesa (ver "No aplica en bloque").
2. **Selectores ObjC.** Definiciones de método `-`/`+` en los `.m` del plugin de referencia frente a `metal/frontal/*.m`,
   y además, con el inventario del proyecto (`metal/tools/juegos/nvgmetal_selectores.py`, que suma `@property`/`@synthesize`),
   más los selectores que nuestro frontal añade en tiempo de ejecución (`class_addMethod`, tablas `{ "sel", tipos, IMP }`):

   | | Solo métodos | Con propiedades | + dinámicos |
   |---|---|---|---|
   | Referencia | 869 | 953 | — |
   | xnu-nvg | 785 | 881 | 897 |
   | Les faltan a los nuestros (bruto) | 292 | 333 | — |

   De los 333 se quitan 132 nombres internos suyos (ayudantes privados, métodos de colecciones propias, fragmentos de
   macros) → **201 selectores públicos o SPI de Apple**; 8 ya los añadimos en tiempo de ejecución → **193 faltan**.
   Por familia: 56 de `MTL4*`, 49 de MetalFX de macOS 26 (interpolador y escalador con eliminación de ruido),
   30 de otros protocolos del SDK (de ellos 16 de macOS 26) y 58 que no están en el SDK 26.5 (SPI de Apple). Clasificación
   con `metal/docs/juegos/datos/mapa_sdk.json`.
3. **Familias AIR.** Todos los nombres `air.*` de su traductor (y su plugin) frente a `air2nvvm.cpp` (literales, prefijos
   `starts_with`, nombres base comparados en las tablas de matemáticas, enteros y SIMD; `mathlib/` incluido).
   Normalización: sin `air.`, sin sufijos de tipo/variante tras el primer punto, sin `fast_`/`native_`, sin dimensión de
   textura final. **Referencia 436 familias, nuestras 380, 171 nominales faltan.** Revisadas a mano: ~45 son nombres de
   sus pruebas o marcadores internos y ~45 ya las cubre un prefijo nuestro (`air.get_width_*`, `air.quad_*`,
   `air.sample_*_grad`…). **Faltan de verdad 83 familias**, agrupadas en AIR-001…AIR-025; 12 de ellas no aplican
   (tensores y matrices 16x16x16 de Metal 4, built-ins de OpenCL).
4. **Cruce** con `AUDITORIA-REFERENCIA.md` (ids R/F/A/M/S/V/G/U/E/X), `historico/RECHAZOS.md`, `PENDIENTES.md` y `grep` en el árbol.
   Estado: **hecho** (+commit o fichero), **=ID** (ya es fila de la auditoría; mirar allí su estado), **NUEVA** (no hay
   fila ni código que lo haga; "comprobar: fichero" = hay código relacionado que hay que leer o probar antes de cerrarlo),
   **no aplica** (+motivo).

Áreas: MTL = NVGMetal (frontal/core), AIR = air2nvvm, FBR = NVGFramebuffer, ACC = NVGA, RMP = NVGRM, VID = NVGVideo,
GL = OpenGL. Prioridad: P0 rompe el escritorio o el login; P1 rompe apps/juegos comunes; P2 paridad; P3 largo plazo.

---

## Tabla principal

### Registro de cambios (C-…)

| ID | Origen | App(s) | Síntoma | API / selector / intrínseco | Comportamiento esperado | Prueba | Área | Estado en xnu-nvg | Prio |
|---|---|---|---|---|---|---|---|---|---|
| C-001 | Unreleased | Opera, Arc, Vivaldi, apps Electron/CEF | WebGL sin Metal en navegadores no listados | ANGLE (backend Metal) | Cualquier proceso que lleve ANGLE usa Metal sin lista de apps | Abrir una página WebGL2 en Vivaldi: contexto Metal y 0 rechazos | MTL | =M26 (8fe12a5, equivalente) | P1 |
| C-002 | 3.4 | Mensajes y apps con muchas clases ObjC | Caída al lanzar | `objc_copyClassList`, comprobación de clase | El plugin no recorre todas las clases del proceso y comprueba clases de forma segura | Lanzar Mensajes con el plugin: sin caída | MTL | =M25 (no aplica: solo nuestra imagen) | — |
| C-003 | 3.2 | World of Warcraft | Fragment shaders rechazados | `air.interpolate_center_*` | Interpolar en el centro = lectura simple de la entrada | Fragment con `interpolate_at_center()` compila | AIR | hecho 3831407a (=S2) | — |
| C-004 | 3.2 | Photoshop | Caída en la canalización de shaders | `newLibraryWithData:` desde varios hilos | Lectura/traducción de bibliotecas segura entre hilos (o de una en una) | 8 hilos cargando 8 `.metallib` a la vez: sin caída | AIR | =S10 | P1 |
| C-005 | 3.2 | Monitores HDR10 / 30 bits | Rango de timing solo con 8 bpc | `kIOFBTimingRange`, profundidades de la conexión | Ofrecer 10 bpc con 30 bits/HDR y republicar al llegar el EDID | `ioreg`: el rango anuncia 10 bpc con HDR activo | FBR | =F6 | P2 |
| C-006 | 3.2 | Apps con memoria propia | Importación de memoria de host rechazada sin causa | `newBufferWithBytesNoCopy:length:options:deallocator:` | El rechazo dice el error, la alineación pedida y el desplazamiento de página | Buffer no alineado: el log nombra la alineación | MTL | hecho 16d1cac (el rechazo nombra la alineación, los bytes del puntero dentro de su página y lo que sobra de la longitud; test_args) | P3 |
| C-007 | 3.2 | Codificación en RTX 40 | El primer motor NVENC no abría | Sesión NVENC | Si un motor no abre, probar el siguiente | — | VID | no aplica: RTX 5050 con un motor; revisar si cambia la tarjeta | P3 |
| C-008 | 3.2 | — | Pantalla negra tras el sueño | Despertar de la pila de pantalla | Reintentar el encendido (250 ms–2 s, hasta 8 veces) mientras la pila reanuda | Dormir/despertar 10 veces: imagen siempre | FBR | hecho aaa86c71 (=F2) | — |
| C-009 | 3.2 / 1.3 / 2.0.0 | — | Monitor conectado tras arrancar sin ninguno queda negro | Hotplug | Levantar la pila de pantalla al primer monitor | Arrancar sin monitor, enchufar: imagen | FBR | =F3 (3819cb8a) | P1 |
| C-010 | 3.2 | — | Rotación de 180° no hacía nada | Rotación (`kIOFBTransform`) | 180° aplicado como 90/270 | Ajustes > Pantallas > 180°: imagen girada | FBR | =F20 (comprobar 180) | P2 |
| C-011 | 3.2 / 2.9 | — | HiDPI ofrecido sobre el modo del firmware; tasas altas perdidas en HiDPI | Modos escalados | HiDPI sobre la trama completa del panel, conservando las tasas más altas | Lista de modos: HiDPI a la tasa máxima | FBR | =F7 | P2 |
| C-012 | 3.2 | Tarjetas con BAR1 de 64/256 MB | Sin sitio para superficies | Reserva de scanout | Reserva según tamaño de BAR1 y nº de monitores | — | FBR | =F8 | P3 |
| C-013 | 3.2 / 2.9 | — | Shader con stencil export no compila | `air.stencil` (salida de stencil) | Si no hay export, ruta alternativa en vez de rechazo | Sonda stencil export: 0/4096 | AIR | hecho ebfa0173 (=S3) | — |
| C-014 | 3.2 / 2.5.5 | Escritorio remoto (UU Remote) | No se encuentran fotogramas clave | `kCMSampleAttachmentKey_NotSync` | El clave no lleva la marca; el resto sí | Codificar 60 cuadros: 0 claves con NotSync | VID | hecho 9b80d246 (=V3) | — |
| C-015 | 3.2 / 2.5.5 | — | Log del kernel inundado | — | Tope de líneas/s con recuento de descartes | — | ACC | hecho (=R4) | — |
| C-016 | 3.2 | Monitores >60 Hz | Arranca a 60 Hz | Modo inicial | Arrancar en la tasa preferida | Arranque frío: modo inicial = preferido | FBR | hecho 8e75d41e (=F1) | — |
| C-017 | 3.2 | Cualquier placa cuya BAR1 se mueve | Congelación con la pantalla verbose | Movimiento de BAR1 | Apagar la consola y esperar a las otras funciones PCI antes de mover la BAR; restaurar en toda salida | Arranque `-v` con BAR1 movida: sin congelación | RMP | comprobado: ya funcionaba (consola silenciada antes de mover BAR1 y devuelta si no se movió: `place_bar1`; rechazos sin escribir y consola que sigue a BAR1: test_conformance, no ejecutado aquí: necesita K0c) · falta K1 (`-v` con BAR1 movida) | P2 |
| C-018 | 3.2 / 2.9 / 3.0 | WindowServer, login | Watchdog o login lento mientras se traducen shaders | Traducción de bibliotecas y variantes | Traducir en segundo plano, varios trabajadores, el hilo principal no espera variantes no empezadas | Primer login tras borrar caché: sin watchdog | MTL | =M27 | P1 |
| C-019 | 3.2 | Paneles 165/240 Hz | Medio cuadro perdido esperando el latch del flip | Flip | Diferir la espera del latch a ≥143 Hz | — | FBR | =F5 | P2 |
| C-020 | 3.2 | Brillo y entrada del monitor por DDC | No funciona | `IOI2CInterface` con el id de interfaz que pide macOS | Bus I2C publicado | Herramienta DDC cambia el brillo | FBR | =F14 | P2 |
| C-021 | 3.2 | Portátiles | Compositor con boost permanente | Boost de GPU | Las apps tienen boost, el compositor no | — | ACC | =E1 | P3 |
| C-022 | 3.2 / 2.9 | RTX 50 | AV1/VP9 por hardware con bordes mal | VideoToolbox, decodificación | Relleno correcto de bordes en tamaños no múltiplos del bloque | Clip AV1 1920x1080: framemd5 = referencia | VID | =V5 (comprobar bordes) | P2 |
| C-023 | 3.2 / 2.9 / 2.0.0 | — | Cualquier proceso mapea registros de la GPU | Mapeo de BAR0, páginas fijadas, detalles de la tarjeta | Solo root/WindowServer | Proceso normal: mapeo rechazado | RMP | =R6 | P2 |
| C-024 | 3.2 | — | Una traducción fallida abortaba al llamador | `newLibraryWithData:error:`, `newFunctionWithName:` | Traducción fallida → nil + `NSError`; sin programas externos; bitcode crudo rechazado | Biblioteca AIR corrupta: NSError, el proceso sigue | AIR | hecho aab3bd0 (check_corrupt_air: rechazo con mensaje, el proceso sigue; LLVM no garantiza sobrevivir a cualquier bit alterado; el rechazo de bitcode crudo en newLibraryWithData es del frontal MTL, no comprobado aquí) | P1 |
| C-025 | 3.1 | Pantalla de bloqueo y login (SecurityAgent, loginwindow; imagen de usuario por VFX) | Caída en bucle "Floating point exception" | Kernels de ray tracing de VFX: valor guardado en struct local y leído en helper; texturas/punteros devueltos por helpers | Todos los kernels compute de VFX compilan; un pipeline que falla devuelve nil+error | Compilar los 312 kernels de VFX: 312/312 | AIR | =S10 | P1 |
| C-026 | 3.1 | Kernels grandes | Error interno del compilador | Lecturas más anchas que su alineación | Partirlas en lecturas que el hardware acepta | Kernel con `packed_float4` desalineado compila | AIR | =S10 | P2 |
| C-027 | 3.0 | Dock, iconos, apps al lanzar | Proceso pierde la GPU tras login | Memoria de comandos | — | — | — | no aplica: contrato de NVK (el pushbuffer es del driver propietario) | — |
| C-028 | 3.0 | Ajustes > Pantallas | Cuelga segundos al abrir | Inspección repetida del texto de un shader | Respuestas de inspección por biblioteca guardadas, no recalculadas en cada llamada | Abrir Pantallas: <200 ms | MTL | hecho b0491ee (reflexión guardada por biblioteca, `NVGMTLResources.m`); falta GPU (nvgmetal_reflect C-028) | P2 |
| C-029 | 3.0 | Canon CaptureOnTouch, OpenCore Configurator (SDK antiguo) | Caída al lanzar | `MTLCreateSystemDefaultDevice`, dispositivo rechazado | Un dispositivo rechazado no tumba la app | App con SDK 10.15: arranca | MTL | =M24 (la versión no aplica; comprobar el rechazo limpio) | P2 |
| C-030 | 3.0 / 2.6.5 | Photo Booth | Vista previa negra | `MTLPixelFormatGBGR422`, `BGRG422` | Texturas 4:2:2 por defecto | Photo Booth muestra imagen | MTL | hecho decc045 (=M17) | — |
| C-031 | 3.0 | WindowServer con vídeo | Mucho tiempo en el kernel | Marcado de superficies | Una vez por commit, no por textura y pasada | — | ACC | =A3 | P2 |
| C-032 | 3.0 | — | Apagado colgado | Muestreo de uso | Una lectura que no vuelve para el muestreador | — | ACC | hecho (=E4) | — |
| C-033 | 3.0 | — | Copia buffer→imagen multisample | `copyFromBuffer:…toTexture:` | Rechazada con nombre | — | MTL | hecho (=M23) | — |
| C-034 | 3.0 / 1.15 | — | Monitor como TV 1920x1080 tras reiniciar | EDID provisional | La memoria de scanout no depende de la primera identificación | — | FBR | =F9 | P2 |
| C-035 | 2.9 | WindowServer | Cuelgue tras dormir la pantalla | Presentación asíncrona | Un cuadro sin destino se descarta; el swap asíncrono sigue | Dormir pantalla 60 s con animación: WS responde | MTL | comprobado por lectura: presentDrawable presenta en el handler scheduled/completed, nada espera al destino; pantalla dormida: falta GPU | P1 |
| C-036 | 2.9 | WindowServer | Abort por command buffer nil tras perder la GPU | `commandBuffer` → `MTLCommandBufferErrorDeviceRemoved` | Error propio y causa en el log | Inyectar pérdida: CB con error, sin nil | MTL | =M1 (paso 1 hecho) | P0 |
| C-037 | 2.9 | WindowServer | Caché de shaders perdida en cada reinicio (sandbox) | Caché persistente | Carpeta elegida por una escritura real | Reiniciar: 2.º login sin traducir | MTL | =M27 | P1 |
| C-038 | 2.9 | — | Entradas de caché a medias usadas | Caché de shaders/pipelines | Cada entrada demuestra estar entera (longitud + hash) antes de usarse | Truncar una entrada: se recompila sin caída | MTL | comprobado: ya funcionaba ef1c65d (test_shader_cache: entrada truncada = dañada, se traduce otra vez; longitud + SHA-256) | P2 |
| C-039 | 2.9 / 1.1 | — | Modo fallido al arrancar mata el framebuffer; petición rechazada para la pantalla | Modeset | Fallo aislado, se sigue con el modo del firmware | — | FBR | hecho 3819cb8a (=F18) | — |
| C-040 | 2.9 | — | GSP atascado retiene el sistema | Llamada GSP | Fallar en el primer timeout | — | RMP | =R5 | P2 |
| C-041 | 2.9 | — | Textura con vista movida entre memorias | Paginación de VRAM | Una textura que tiene vistas nunca se migra | Textura + vista bajo presión de VRAM: contenido intacto | MTL | =M41 | P2 |
| C-042 | 2.9 | — | Samplers estáticos en otro device | Samplers `constexpr` | En el device del shader | — | MTL | no aplica: una sola GPU | — |
| C-043 | 2.9 | Placas que no arrancan tras apagar macOS | Sin POST / apagado colgado | Apagado | GPU en reposo y BAR devuelta al firmware | — | RMP | =R1 | P1 |
| C-044 | 2.9 | — | BAR1 fuera de lo mapeable, BAR ausente de la lista, bus mastering encendido por el firmware | PCI | Recortar/recuperar la BAR; bus mastering apagado hasta arrancar | — | RMP | =R7 (resto no aplica: RTX 5050 con ReBAR 8 GB) | P3 |
| C-045 | 2.9 | Ventanas BAR1 pequeñas | Fragmentación | Reparto de superficies | Tamaños redondeados a clases | — | ACC | bloqueado: sin medida de fragmentación; BAR1 se redimensiona a 8 GiB por defecto (D-K32), el caso de ventana pequeña no se reproduce aquí | P3 |
| C-046 | 2.9 | — | Coste por mapeo | Conexión de user client | Una conexión con muchos mapeos de CPU | — | ACC | bloqueado: coste por mapeo sin medida; necesita K1 | P3 |
| C-047 | 2.9 | Paneles 240/300 Hz | Negro por encima de 60 Hz | `kIOFBTimingRange` (reloj de píxel y tasa máximos) | Rango hasta 2,7 GHz y 540 Hz, o el que pidan los modos del EDID | `ioreg`: rango ≥ el mayor modo del EDID | FBR | hecho 57617de (kIOFBTimingRange siempre, tras cada enumeración; nvgfb_timing_limits, test_core) ·  (`ioreg`); K1 reinicio6 (NVGFB 0.1.11): OK, 0 pánicos/Xid | P2 |
| C-048 | 2.9 | — | Tasas mitad/cuarto en paneles ≥240 Hz | Modos derivados | — | — | FBR | =F15 | P3 |
| C-049 | 2.9 / 2.5.0 | 4K por adaptador DP→HDMI; HDMI 12 bits | Modos que RGB no lleva | YUV 4:2:0, 12 bpc | Ofrecerlos si el monitor los admite | — | FBR | =F13 | P3 |
| C-050 | 2.9 / 1.14.0 | 4K 120 Hz | Negro / parpadeo | DSC según el conector | — | — | FBR | =F4 | P1 |
| C-051 | 2.9 | Dos monitores iguales | Perfiles de color mezclados | Ubicación en el registro | Una por monitor | — | FBR | =F10 | P2 |
| C-052 | 2.9 / 2.1.0 | — | Gamma del login | LUT | Aplicada antes del login | — | FBR | =F12 | P3 |
| C-053 | 2.9 | — | Cambio de modo cuelga el kernel | Puerta de pantalla | Espera acotada | — | FBR | =F18 | P2 |
| C-054 | 2.9 | — | Ficheros de override de EDID ignorados | Overrides de pantalla del sistema | Honrar el EDID de override y tramas de arranque menores | Override con un modo extra: aparece | FBR | bloqueado: un override con un modo extra llega como timing detallado de CoreDisplay; hoy solo se aceptan los rotados sobre rasters propios (validateDetailedTiming). Aceptar timings arbitrarios validados por NVKMS es trabajo aparte · falta K1 | P3 |
| C-055 | 2.9 / 2.4 / 2.4.4 | Codificación HW, FFmpeg, Screen Sharing | Sin codificador, baja latencia rechazada, preguntas de tasa de píxeles sin respuesta | `VTRegisterVideoEncoderWithInfo`, `EnableLowLatencyRateControl`, `MaxEncoderPixelRate`/`MaxDecoderPixelRate` | Codificadores registrados y respuestas reales | Screen Sharing alto rendimiento conecta | VID | hecho 9b80d246, dcc9a02a (=V1, V2) | — |
| C-056 | 2.9 | Clientes HEVC 4:4:4 | Perfil no nombrado | `kVTProfileLevel_HEVC_Main444_*` | Nombrar el perfil si el NVENC lo codifica | Pedir Main 4:4:4: sesión creada | VID | bloqueado: nvg_venc solo codifica 4:2:0 (chroma_format_idc 420); nombrar Main 4:4:4 sin codificarlo sería anunciar lo que no hay | P3 |
| C-057 | 2.9 | — | Flujos hostiles en los parsers | HEVC/H.264/AV1 | Sin caídas | Fuzzing | VID | hecho 6e40b477 (=V8) | — |
| C-058 | 2.9 | Roblox, Photoshop (toolchain nueva) | Compute rechazados | Operando extra de atómicos en AIR 2.9 | Aceptarlo | Kernel con atómico de Xcode 16.x compila | AIR | =S10 | P1 |
| C-059 | 2.9 | Apps que crean shaders al arrancar | No abren documentos | Tablas de samplers de ámbito de programa | Bajarlas | Shader con sampler global compila | AIR | =S10 | P1 |
| C-060 | 2.9 | Terminales WebGL | No dibujan texto | Lecturas de textura y sampler | El traductor no elimina lecturas de textura/sampler como si fueran muertas | Fragment que solo muestrea en una rama: el texel llega | AIR | comprobado: ya funcionaba (check_air_rows rowBranchSample; falta GPU) | P1 |
| C-061 | 2.9 | DaVinci Resolve (visor) | Shader mal | Vectores cargados de arrays escalares dentro de un struct | Carga correcta | Kernel que lee `float3` de `struct{float a[N];}`: valores exactos | AIR | comprobado: ya funcionaba (check_air_rows rowStructVec: la carga float3 conserva align 4; falta GPU) | P2 |
| C-062 | 2.9 / 2.6.5 | WebGL, juegos | Rechazo | Samplers elegidos por condición, índice o cadena de compare | Muestrear por candidato | `cond ? s0 : s1` compila y da el texel correcto | AIR | =S10 | P1 |
| C-063 | 2.9 | Compute con `stage_in` | Formatos/strides ignorados | `stageInputDescriptor` | Respetarlo | — | MTL | hecho 59aa75a5 (=M8) | — |
| C-064 | 2.9 | — | Rechazos varios | Encoders de argumentos anidados (`newArgumentEncoderForBufferAtIndex:`), arrays de vectores en threadgroup indexados como escalares, selects de punteros comparados | Traducir/codificar como Apple | Sonda con encoder anidado y `threadgroup float4 a[N]` indexado por componente | AIR | parte AIR hecho 4bb6778 (check_air_rows rowTgScalar en CPU: float4 threadgroup indexado como escalar, selects de punteros comparados); encoders de argumentos anidados NUEVA (área MTL: newArgumentEncoderForBufferAtIndex: devuelve nil) | P2 |
| C-065 | 2.9 / 2.7.1 / 2.8 / 3.0.x | Apps OpenGL (Apple GL sobre Metal) | CPU por draw | Binds y pipelines repetidos | Sin formateo de cadenas ni re-binds redundantes por draw | — | GL | =G3 | P3 |
| C-066 | 2.9 | Compute | Bytes perdidos | `setBuffer:offset:atIndex:` con offset no alineado y escritura | Los bytes escritos llegan a su sitio | Kernel escribe con offset 2: buffer exacto | MTL | comprobado: ya funcionaba ca469db (test_device 1b: offset 4, escritura exacta y palabra anterior intacta) | P2 |
| C-067 | 2.9 | Herramientas de sistema | Faltan campos | Campos de revisión e id de renderer que publican los aceleradores de Apple | Publicarlos en el servicio del acelerador | `ioreg -c IOAccelerator`: campos presentes | ACC | comprobado: ya funcionaba (nvga_gate.cpp publica IOAccelRevision=2 e IOVARendererID; K1 `k1-results/tanda-20261215-005607/30-acc/acc-ioreg.txt`) | P2 |
| C-068 | 2.9 / 2.3.6 / 2.7 | — | Capacidades inventadas; working set recortado | `supportsVertexAmplificationCount:`, filtrado float32, MSAA, `recommendedMaxWorkingSetSize` | Decidir cada respuesta con lo que el Vulkan real reporta | Comparar respuestas con `vulkaninfo` | MTL | =M37 | P1 |
| C-069 | 2.9 / 2.7.2 | — | Barycentrics anunciados sin soporte | `supportsShaderBarycentricCoordinates` | Solo si Vulkan los da | — | MTL | hecho (=M37, BARYCENTRICS) | — |
| C-070 | 2.9 | — | Leer color con framebuffer fetch | Emulación de fetch en pipelines que leen color | Lectura del color actual | Blend programable: resultado igual al de Apple | MTL | =M42 (y fetch por copias, PENDIENTES §4) | P2 |
| C-071 | 2.9 | — | Limitador de FPS, Game Mode, colores, Vulkan para apps, herramienta tipo smi | — | — | — | — | =M32, M33, F13, G5, E2 | P3 |
| C-072 | 2.9 | — | Funciones experimentales: HDR/30 bits/VRR, RT por hardware, texturas dispersas, tile, amplificación, ICB por GPU | — | — | — | MTL | =F6, M36, M13, M14, M10, M12 | P2 |
| C-073 | 2.9 | — | Constantes de función resueltas en un solo módulo | Function constants | Especializar sin rehacer el módulo entero | — | AIR | comprobado: ya funcionaba (check_static_init: --fc especializa la función al traducirla; de un metallib solo se carga el módulo de esa función, loadModule) | P3 |
| C-074 | 2.8 | Monitores con modos solo YCbCr | Negro | Formato de color | Dejar el formato al modeset de NVIDIA | Modo solo YCbCr: imagen | FBR | comprobado: ya funcionaba 295091f (test_core: colorFormat/colorBpc UNKNOWN, NVKMS elige; también en nvgfb_gc.c) · falta K1 | P2 |
| C-075 | 2.8 | — | Firmware de GPU no cargado si `/Library` no está montado | Carga del firmware GSP | Copia de respaldo | — | RMP | bloqueado: la copia de respaldo necesita un sitio legible antes de montar Datos (el volumen del sistema está sellado, Preboot no se monta); decisión de instalación. Hoy la apertura espera al volumen durante el arranque (`wait_for_firmware_volume`) | P2 |
| C-076 | 2.8 | Juegos con MetalFX | — | MetalFX temporal / interpolador / eliminación de ruido sobre DLSS | — | — | MTL | =M35 (en pausa) | P3 |
| C-077 | 2.8 | Juegos | Metal 4 | `MTL4*` | — | — | MTL | no aplica: macOS 26 (=M34) | — |
| C-078 | 2.8 | Juegos con ray tracing y frame generation | Sin VRAM y caída | `newHeapWithDescriptor:` (`MTLHeapTypeAutomatic` ≥256 MB) | Memoria del heap por trozos según se usa, no toda al crear | Heap de 2 GB con 22 KB dentro: VRAM usada del orden de un trozo | MTL | hecho 5020dfe | P1 |
| C-079 | 2.8 | Sesiones largas de juego | Congelaciones | Liberar/reusar imágenes | Sin recorrer todas las imágenes vivas (índice) | 100 000 texturas creadas/liberadas: tiempo constante | MTL | hecho 1a1d930 (tabla de riesgos rehecha sin crecer: 100 000 imágenes, capacidad ≤ 64; test_exec) | P2 |
| C-080 | 2.8 | — | Copia rechazada | `copyFromTexture:…toTexture:…` entre formatos de igual tamaño de texel | Copiar, como Metal permite | RGBA8 → R32Uint: bytes iguales | MTL | comprobado: ya funcionaba test_textures copy_formats (95cb1fe) | P2 |
| C-081 | 2.8 | — | Dibujo perdido | Attachment con orden de canales distinto del pipeline (BGRA en RGBA) | Dibujar como en GPUs Apple | Pipeline RGBA8 sobre textura BGRA8: colores correctos | MTL | hecho ce69c5e | P1 |
| C-082 | 2.8 / 2.7 / 1.1 | — | Recursos liberados con trabajo en vuelo | Heaps, `useHeap:`, conjuntos de residencia | Vivos hasta que la GPU termina | Liberar tras commit: sin fallo de página | MTL | =M30, M2 | P2 |
| C-083 | 2.8 | — | CPU por draw | Encoders paralelos, `gpuAddress` | Sin cerrojo cuando ya se conoce | — | MTL | comprobado: ya funcionaba (sub-encoders paralelos graban sin cerrojo entre ellos, `NVGMTLParallelRender.m`; gpuAddress lee el campo sin cerrojo) | P3 |
| C-084 | 2.8 | — | Pools de comandos | Memoria de comandos en placas compartidas | — | — | — | no aplica: NVK | — |
| C-085 | 2.8 | Cyberpunk 2077 | Sin ray tracing | `recommendedMaxWorkingSetSize` | — | — | MTL | no aplica: respuesta ajustada para una app | — |
| C-086 | 2.8 | Cyberpunk 2077 | Sin frame generation | Versión del sistema | — | — | MTL | no aplica: falsear la versión por app | — |
| C-087 | 2.8 | — | Rechazo | Atómico sobre array local sin índice | Traducir | Kernel con `atomic_int a[1]` local: valor correcto | AIR | comprobado: ya funcionaba (check_air_rows rowTgAtomicNoIndex; falta GPU) | P2 |
| C-088 | 2.8 | — | — | Buffers no-copy Managed | Copia de trabajo en VRAM | — | MTL | =M29 | P3 |
| C-089 | 2.7.2 | Apps para macOS 26 | "unrecognized selector" | `requiredThreadsPerThreadgroup` del pipeline | — | — | MTL | no aplica: API de macOS 26 (SEL-011) | — |
| C-090 | 2.7.2 | — | Depth bounds sin efecto | `setDepthTestMinBound:maxBound:` | — | — | MTL | no aplica: API de macOS 26 (SEL-011) | — |
| C-091 | 2.7.2 | — | Vistas por descriptor; mapa de attachments | `newTextureViewWithDescriptor:`, `setColorAttachmentMap:` | — | — | MTL | no aplica: API de macOS 26 (SEL-011) | — |
| C-092 | 2.7 | Juegos con varias pasadas compute | Fallos de página aleatorios, iluminación basura | `MTLDispatchTypeConcurrent` junto a pases de render | Orden correcto entre compute concurrente y render | Compute concurrente que escribe y render que lee: sin carreras | MTL | hecho (`NVGMTLCommands.m`: concurrente corre en serie) | — |
| C-093 | 2.7 | Sesiones largas | Conexiones GPU agotadas | Caché de pools de comandos | Acotada | 10 000 command queues creadas/liberadas: sin agotar | MTL | comprobado: ya funcionaba 9254791 (test_queue: 10 000 colas creadas/liberadas, pools y timelines hechos = destruidos) | P3 |
| C-094 | 2.7 | — | Fallo de GPU | Shader que usa un heap con el que no se creó | Rechazo al crear, no fallo en GPU | — | MTL | bloqueado: requisito ambiguo; en Metal 3 un pipeline no se crea con un heap, así que no hay nada que rechazar al crear sin inventar una regla | P3 |
| C-095 | 2.7 | Juegos con RT | Transformadas de instancia mal | `instanceTransformationMatrixLayout`, builds de AS en GPU, en paralelo | Respetar el layout y construir en GPU con VRAM comprobada | Sonda RT con matriz column-major | MTL | =M36 (layout ya en `NVGMTLRayTracing.m`) | P3 |
| C-096 | 2.7 | — | Escritura a textura hallada por heap | Argument buffers con storage images/texel buffers | Escribible | — | MTL | hecho (RECHAZOS: lectura/escritura en AB Tier 2) | — |
| C-097 | 2.7 | HDR / 10 bits | Compute no escribe | `MTLPixelFormatBGR10A2Unorm` con `MTLTextureUsageShaderWrite` | Escritura desde compute | Kernel escribe BGR10A2: lectura exacta | MTL | bloqueado: el driver no da STORAGE_IMAGE a A2R10G10B10 (0x1dd81); escribir exigiría cambiar R↔B en el shader según el formato del binding, que air2nvvm no conoce al traducir. Hoy se rechaza con motivo; falta GPU | P2 |
| C-098 | 2.7 / 2.5.1 | Blender (modo edición) | Escrituras a sRGB perdidas | Texturas `*_sRGB` con escritura de shader | Escritura codificada sRGB como en un Mac (vista UNORM de almacenamiento) | Kernel escribe 0,5 en RGBA8_sRGB: byte 188 | MTL | bloqueado: NVIDIA no da STORAGE en *_sRGB; la vista UNORM hace llegar la escritura pero codificarla en sRGB requiere que el traductor sepa el formato en ejecución (air2nvvm) | P1 |
| C-099 | 2.7 | — | Draw descartado | Pipeline que no coincide con el pase abierto | Reiniciar el pase conservando attachments | Cambiar a pipeline con otro formato de depth a mitad de pase: draw visible | MTL | hecho ce69c5e (variante con los formatos del pase, sin reiniciar el pase) | P1 |
| C-100 | 2.7 | — | Texturas sin preparar | Dispatch indirecto + `useResource:usage:` | Preparar antes las texturas declaradas | Dispatch indirecto que lee una textura de `useResource`: valor correcto | MTL | comprobado: ya funcionaba (test_args: dispatch indirecto que lee una textura y una storage de useResource, valores exactos) | P2 |
| C-101 | 2.7 | — | Traducción incorrecta | `make_filled_simdgroup_matrix`, ámbitos de barrera, threadgroup direccionado por bytes, phis de punteros, aritmética de direcciones, muestreo en coordenadas de píxel | Traducir correcto | Sondas por cada uno | AIR | hecho en parte (S4 init_filled); resto =S10 | P2 |
| C-102 | 2.7 / 2.4.4 | — | Shaders que llaman funciones visibles/tablas | Visible/intersection function tables | Traducir una vez conocidos los destinos | — | AIR | =M5 | P1 |
| C-103 | 2.7 | — | Perfiles por aplicación; convolución con tensor cores en lugar de MPS | — | — | — | — | no aplica: ajustes por app / sustituye kernels de Apple | — |
| C-104 | 2.6.6 | Launchpad, iconos de Chrome | Iconos negros | Textura sobre IOSurface sin uso declarado (`MTLTextureUsageUnknown`) | Uso desconocido = cualquier uso, escritura de shader incluida | Escribir desde shader en textura IOSurface usage 0: llega | MTL | hecho (`nvg_render.c`: 0 = cualquier uso); escritura comprobada: d2c0b7c (test_textures usage0: vista storage como con ShaderWrite) | P1 |
| C-105 | 2.6.6 | Logic Pro (mezclador Dolby Atmos) | Caída | Subida a textura sin imagen detrás | Rechazar la copia y nombrar la textura | `replaceRegion` en textura sin respaldo: sin caída | MTL | hecho 34bf52e (replaceRegion/getBytes sin VkImage: rechazo con formato, tamaño, nivel y slice; antes caía; test_textures unbacked) | P2 |
| C-106 | 2.6.6 / 2.6.5 | QQ (avatares) | Un clear tardío borra una subida nueva | `replaceRegion:…` tras trabajo GPU pendiente | Las subidas de CPU quedan ordenadas tras las lecturas/escrituras GPU previas | Clear + commit; `replaceRegion`; leer: lo subido | MTL | =M28 | P1 |
| C-107 | 2.6.6 | QQ (iconos SVG, ANGLE) | Shader rechazado | Llamada a asm inline vacío | Ignorarla | Shader ANGLE con `asm ""`: compila | AIR | hecho bfcba41 (check_air_rows) | P1 |
| C-108 | 2.6.6 | Hades (texto de menús) | Texto no dibuja | Lectura de puntero a través de un merge de ramas | Traducir | Phi de punteros a `constant`: valor correcto | AIR | =S10 | P1 |
| C-109 | 2.6.6 | Darkest Dungeon II | Shaders rechazados | `air.map_screen_to_physical_coordinates` | Sin mapas de tasa: devolver las coordenadas sin cambio | Ver AIR-001 | AIR | hecho bfcba41 (=AIR-001) | P1 |
| C-110 | 2.6.6 | — | Copia buffer→textura fallida sin datos | `copyFromBuffer:…toTexture:` | El log nombra formato, tamaños y región | — | MTL | hecho 1b9c0e9 (el motivo lleva copia, formato, tamaño, nivel, slice, región y longitud del buffer; test_textures) | P3 |
| C-111 | 2.6.5 | three.js / WebGL con sombras | Sombra vacía o shader rechazado | Sampler leído por la tabla de texturas de ANGLE; arrays de samplers | Cada elemento con su estado | Página con 2 luces y sombras: mapas correctos | AIR | =S10 | P1 |
| C-112 | 2.6.4 | Juegos y WebGL (atlas, sombras, materiales) | Todos los elementos leen el primero | `array<texture2d, N>` indexado (constante o calculado) | Cada índice su textura | Shader con 4 texturas en array: 4 colores | AIR | hecho bfcba41 (check_air_rows; firma inferida; falta GPU) | P1 |
| C-113 | 2.6.4 | Machinarium y shaders de herramientas antiguas | Rechazo | Sampler `constexpr` escrito en el shader | Reconocerlo | `.metallib` de Xcode 11 con constexpr sampler compila | AIR | hecho 06a0349 (estado constexpr en i64/struct; firma antigua inferida: no hay .metallib de Xcode 11 en el corpus; falta GPU) | P1 |
| C-114 | 2.6.5 | WindowServer con el HUD de Metal | Ventana blanca colgada | `presentDrawable:` | Drawables presentados en su propia cola | `MTL_HUD_ENABLED=1` en una app: sin cuelgue | MTL | hecho 529542a (presents en cola serie propia, fuera del hilo de envío de nvg-core); falta GPU (nvgmetal_present hud-present) | P2 |
| C-115 | 2.6.5 | Grabación de pantalla | Cuadros desordenados | Presentación / captura | Cuadros en orden | Grabar 10 s: timestamps crecientes | ACC | =A4 | P2 |
| C-116 | 2.6.5 | Civilization VI | Sombras | `air.gather_compare_depth_*` | Gather con comparación | Ver AIR-002 | AIR | hecho bfcba41 (=AIR-002) | P1 |
| C-117 | 2.6.5 | Stellaris | Cube mal | Vista cube de una textura 2D array (`newTextureViewWithPixelFormat:textureType:levels:slices:`) | Muestrear como cube | Vista cube sobre 2DArray de 6 capas: caras correctas | MTL | comprobado: ya funcionaba test_textures views (vista cube de 2DArray de 6 capas); caras: falta GPU | P1 |
| C-118 | 2.6.5 | Homeworld (GL de Apple sobre Metal) | Texturas | Formato ARGB8 privado de Apple | Muestreo y subidas | — | GL | bloqueado: el formato ARGB8 privado de Apple no está identificado en la documentación pública; sin K1 que muestre qué formato pide el GL de Apple | P3 |
| C-119 | 2.6.5 | Northgard, Dome Keeper | Pipelines mal | Reflexión: tipo y tamaño de texturas de profundidad | Reportarlos bien | Reflexión de `depth2d<float>`: `textureType`/`textureDataType` correctos | MTL | hecho a476824 + 7827906 + e638c1e; GPU c119 (final19+e638c1e): nvgmetal_reflect PASS 26/26, compute 63/63, 0 Xid | P1 |
| C-120 | 2.6.5 | Hades | Caída | `MTLArrayType.arrayLength` en structs; `commandBuffer` de los encoders | Longitudes conservadas; el encoder devuelve su CB | Reflexión de struct con array; `[enc commandBuffer]` ≠ nil | MTL | hecho b46278a (encoder→CB; sonda nvgmetal_reflect falta GPU) | P1 |
| C-121 | 2.6.5 | Cult of the Lamb | Mips comprimidos mal | Copias de mips BCn menores que un bloque | Copias alineadas a bloque | Copiar mip 2x2 de BC3: sin error | MTL | comprobado: ya funcionaba test_textures optional; textura→textura 452b808 | P1 |
| C-122 | 2.6.5 | Soulstone Survivors | Bloqueo | `globalTraceObjectID` | Sin cerrojo compartido | — | MTL | hecho (`NVGMTLCommands.m`) | — |
| C-123 | 2.6.3 | Infuse y reproductores con escalado Lanczos | "Unable to get MPS kernel" | Kernel MPS de Lanczos (`MPSImageLanczosScale`) | El shader compila; salida igual a un Mac | `MPSImageLanczosScale` 1080→720: PSNR igual | AIR | bloqueado: no hay metallib de MetalPerformanceShaders (MPSImageLanczosScale) en el corpus del proyecto; hace falta capturarlo en el Mac | P1 |
| C-124 | 2.6.3 | Geekbench (ML) | Tests fallan | Convolución depthwise de MPS | Compila y da el resultado | Geekbench GPU completo | AIR | bloqueado: el AIR de MPS (convolución depthwise) no está en el corpus y falta GPU | P2 |
| C-125 | 2.6.3 | Juegos Unity WebGL | Páginas no dibujan | Buffer pasado a función helper | Traducir | Shader con helper que recibe `device float*`: correcto | AIR | comprobado: ya funcionaba (check_air_rows rowHelperBuffer) | P1 |
| C-126 | 2.6.3 | Chrome WebGL2 | Contexto perdido | Fragment que solo escribe texturas (sin salidas de color) | Pipeline válido | Pase sin color con escrituras a textura: dibuja | MTL | comprobado: ya funcionaba 90da4ca (test_render t_no_color: fragment sin salidas de color en pase sin attachments escribe cada píxel) | P2 |
| C-127 | 2.6.3 | DaVinci Resolve | Caída al arrancar | Metadatos de depuración en AIR | Ignorarlos | `.metallib` con `-gline-tables-only`: compila | AIR | hecho 22a3e16 (check_air_rows air_rows_dbg.ll: -g y -gline-tables-only) | P2 |
| C-128 | 2.6.3 | llama.cpp (Metal) | Resultados a cero | Compute | Resultados correctos | Ejecutar llama.cpp Metal con un modelo pequeño | AIR | bloqueado: falta el AIR de los shaders Metal de llama.cpp (toolchain Metal en Mac) y GPU | P3 |
| C-129 | 2.6.3 / 2.5.1 / 2.3.6 | Arrastre de ventanas, scroll | Tirones; copia completa por cuadro | Superficies con VRAM apartada; subida de superficies dibujadas por CPU | Reponer la superficie antes de grabar; subir por copy engine | Arrastrar ventana 4K: sin lectura completa por cuadro | ACC | =A1 | P1 |
| C-130 | 2.6.3 | Dock, Centro de Control | Desenfoque en bloques | Desenfoque de Core Animation | Suave | Captura del Dock comparada con un Mac | MTL | bloqueado: sin detalle de qué API falla (solo captura comparada con un Mac); falta GPU | P2 |
| C-131 | 2.6.3 | Monitor de Actividad, iStat | Sin ocupación ni temperatura de GPU | `PerformanceStatistics` ("Device Utilization %", temperatura) | Publicarlos | `ioreg`: claves presentes | ACC | =paridad ACC del K1 15-dic (temperatura: comprobar `nvga_fam_perf.cpp`) | P2 |
| C-132 | 2.6.3 | — | BAR1 sin ventana de 64 bits | BAR1 | Dejarla donde la puso el firmware | — | RMP | comprobado: ya funcionaba (test_bar1_auto: sin ventana de 64 bits no hay base y BAR1 queda donde la puso el firmware) | P3 |
| C-133 | 2.6.3 / 2.3.6 | Minecraft (packs BSL, Complementary) | GL sin UBO; vertex shaders rechazados | GL | — | — | GL | =G1, G2 | P2 |
| C-134 | 2.6.3 / 2.5.5 / 2.5.4 / 2.1.0 | Discord, Safari, QuickTime, Preview | Vídeo no se ve en procesos con sandbox | Decodificador en el servicio de decodificación del sistema | Registrado donde decodifica cada app | Vídeo en Discord y Safari | VID | =V4 | P1 |
| C-135 | 2.5.5 | Screen Sharing, capturas | Pantalla negra | Textura sobre buffer/IOSurface vista con otro formato (BGRA como RGBA) | Vistas de formatos del mismo tamaño de texel | Vista RGBA8 de textura BGRA8 sobre buffer: válida | MTL | hecho 78bc36c | P1 |
| C-136 | 2.5.4 | Escritorios sin pantalla acelerada | WS en bucle "Failed to create MetalDevice" | Arranque de WS | Arrancar sin aceleración sobre el framebuffer del firmware | — | ACC | no aplica: arranque K1 desde USB | — |
| C-137 | 2.5.2 | QQ (Vision), Geekbench Background Blur | CPU al 100 % minutos | Traducción de un kernel MPS grande | Traducción acotada en tiempo | Traducir el kernel de códigos de barras de Vision: <5 s | AIR | hecho edabdd5 (check_air_rows: kernel de 8000 llamadas ~1 s, antes 8 s; corpus del sistema máx 35 ms; el kernel de Vision no está en el corpus) | P2 |
| C-138 | 2.5.1 | Apple TV, Telegram | Vídeo y ventanas fallan | `BGRA10_XR`, `BGR10_XR` (y sRGB) | Aceptados | Textura BGRA10_XR en GPU | MTL | hecho en GPU (RECHAZOS); CPU/IOSurface siguen rechazados | P2 |
| C-139 | 2.5.1 | — | Escritorio escalado rechazado | Escalador del cabezal | — | — | FBR | =F16 (retirado) | — |
| C-140 | 2.4.4 / 2.3.2 | WindowServer, Safari | Caída por un binding a un objeto que no vive; textura/sampler ausente | Binding de recursos | Objeto de relleno vacío y log | Bindear textura liberada: sin caída | MTL | hecho 0ed598b | P1 |
| C-141 | 2.4.4 | Terminal, iTerm2 | App congelada hasta forzar salida | Finalización de command buffers | Un trabajo terminado sin su marca no bloquea para siempre | Perder una notificación: el CB acaba igual | MTL | comprobado: ya funcionaba test_queue (despertar perdido, 732b93f) | P1 |
| C-142 | 2.4.4 | World of Warcraft | "unable to start up 3D acceleration"; shader de terreno falla | — | — | Arrancar WoW | MTL | bloqueado: sin detalle (la referencia no dice qué API ni qué shader); falta GPU | P2 |
| C-143 | 2.4.4 | Apps wgpu (Tern) | Cierre al lanzar | `llvm.memset` del relleno de un struct local | Traducir | Fragment que pone a cero un struct local: compila | AIR | comprobado: ya funcionaba (check_air_rows rowMemset) | P1 |
| C-144 | 2.4.3 | Escritorio | Congelación y pánico (tope de hilos de `thread_call`) | Vblank y cursor | Una llamada pendiente cada vez | Mover el cursor 5 min a 100 Hz: sin pánico | FBR | hecho a5b4be9 (nvgfb_once.h: cursor, flip y semáforo, una llamada a la vez sin perder petición; test_once) ·; K1 reinicio6 (NVGFB 0.1.11): OK, 0 pánicos/Xid | P1 |
| C-145 | 2.4 | Login tras actualizar | Pantalla negra por caché de shaders vieja | Caché persistente | Clave con la versión del driver; descartar la de otra versión | Cambiar la versión: la caché vieja no se usa | MTL | comprobado: ya funcionaba test_shader_cache (identidad con driverVersion, STALE) y test_s3_keycache (STALE) | P1 |
| C-146 | 2.3.6 | Movimiento del ratón; apps GL | Compositor parado; GL a 60 Hz | Cursor; intervalo de swap GL | Cursor en su hilo; GL a la tasa real | GL con vsync en panel de 100 Hz: 100 FPS | FBR | comprobado: ya funcionaba f30513f (test_core: tasa del modo, 100 Hz; cursor ya en su thread_call, ahora sin acumular: a5b4be9) · falta K1 (GL vsync 100 FPS) | P2 |
| C-147 | 2.3.6 | WindowServer | Basura en pantalla | Pase que lee el color con fetch apagado | Leer una imagen definida, no un descriptor sin bind | — | MTL | =M42 (fetch) | P1 |
| C-148 | 2.3.6 | Dock (insignias), texto | Máscaras en el canal equivocado | Destino A8 | — | — | MTL | hecho b5aabcc (=X3) | — |
| C-149 | 2.3.6 | Minecraft (GL) | Instancias mal | `MTLVertexStepFunctionPerInstance` con `stepRate` >1; depth bias; samplers en argument buffers | Respetarlos | Instancias con stepRate 2 | MTL | comprobado: ya funcionaba ab0b1ec (test_render t_step_rate: 4 instancias con stepRate 2 usan 2 desplazamientos) | P2 |
| C-150 | 2.3.6 | Login, Spotlight, iconservices, Dock | Pipelines perdidos | Referencias `[[visible]]` desactivadas por function constants | No rechazar | Ver AIR-015 | AIR | =M5 (AIR-015) | P1 |
| C-151 | 2.3.4 | Arrastre, Launchpad, juegos | Tirones | Espera de presentación | Como mucho un periodo de refresco, despertando con el evento de pantalla | Medir latencia de presentación | ACC | bloqueado: el trabajador de presentación espera al escritor con sondeo de 1 ms o, con nvgace=1, al aviso del RM con respaldo fijo de 16 ms; llevarlo a un periodo de refresco necesita la tasa del cabezal en la foto de nvgfb y medir latencia en K1 | P2 |
| C-152 | 2.3.4 | WindowServer | "Failed to get a MTLCommandBuffer" | Cuadro tardío | GPU ocupada ≠ GPU perdida | — | MTL | hecho (`nvg_queue.c`: VK_TIMEOUT sigue esperando) | — |
| C-153 | 2.3.2 / 2.3.4 / 2.0.0 | Capturas, ventanas, pantalla de bloqueo | Ventana borrosa o vacía | Lectura de una ventana recién dibujada; trabajo marcado "scheduled" | Terminar el dibujo antes de que macOS lea; scheduled solo tras las escrituras a IOSurface | `screencapture` tras dibujar: contenido completo | ACC | =A4 | P1 |
| C-154 | 2.3.0 | — | El sistema conserva el monitor anterior | Hotplug en el mismo puerto | Releer EDID y modos | Cambiar de monitor en caliente: nombre nuevo | FBR | hecho ed2a491 (otra identidad de EDID en el mismo puerto: EDID y modos nuevos y se enciende el nuevo; test_core) · falta K1 | P2 |
| C-155 | 2.3.0 | Terminal (blend programable) | Texto ausente o roto | Framebuffer fetch | Draws de pases sin todos los attachments; triángulos solapados leen en orden | — | MTL | =M42 | P1 |
| C-156 | 2.3.0 | Paneles >60 Hz | Unos 56 flips/s en 143 Hz | Espera del flip | Despertar con el flip, no sondeo de 1 ms | — | FBR | comprobado: ya funcionaba (test_core: flip completado por FLIP_OCCURRED, `nvgfb_flip_event`; NVGA despierta con el done de nvgfb, sin sondeo de 1 ms) · falta K1 (≥143 Hz) | P2 |
| C-157 | 2.1.0 | Escritorio | Espera a la GPU en cada cuadro | Marcado por ventana | Esperar solo la marca de cada ventana | — | ACC | comprobado: ya funcionaba (test_nvga_present: cada superficie espera solo la marca de su escritor, holds por superficie) · falta K1 | P2 |
| C-158 | 2.1.0 | Blender Eevee | Escena sin luces; GPU colgada | Stencil desde shader; primer lane SIMD activo; valores de bucle tras inlinear; pases sin attachments; targets 3D por capas; samplers en argument buffers; atómicos de imagen en helpers | Cada uno como en Apple | Escena Eevee de prueba | AIR | S3 hecho; partes AIR comprobadas: ya funcionaban (check_air_rows rowEeveeBits: atómico de imagen en helper, simd_is_first, bucle tras inlinear); stencil: S3 hecho (pases por bit, `nvg_render.c`); pases sin attachments: comprobado, ya funcionaba 90da4ca (test_render t_no_color); targets 3D por capas: código en `att_setup`, sin test de host, falta GPU | P1 |
| C-159 | 2.1.0 | — | Parada en CPU | Dispatch indirecto | Leer el grid en GPU | Dispatch indirecto sin espera de CPU | MTL | comprobado: ya funcionaba (test_args: `nvg_args_dispatch_indirect` = vkCmdDispatchIndirect, el grid lo lee la GPU; threads_per_grid de la GPU) | P2 |
| C-160 | 2.0.3 | — | Escritorio congelado al despertar | Sueño/despertar | Memoria y BAR restauradas | — | RMP | hecho (K1 13-dic) | — |
| C-161 | 2.0.0 | — | Negro con cursor | VRAM reservada a la pantalla de arranque repartida | No repartirla | — | FBR | hecho 04ccc89 (sin framebufferConsoleDisabled: la VRAM de la consola sigue reservada; check_console_reserve.sh) ·; K1 reinicio6 (NVGFB 0.1.11): OK, 0 pánicos/Xid | P1 |
| C-162 | 2.0.0 / 1.15 | — | Ventanas con contenido viejo; parpadeo | Buffer reutilizado | No mostrar cuadros viejos | — | ACC | =M39 (hecho e9c2899) | — |
| C-163 | 2.0.0 / 1.15 | Ultrawide 5120x1440, 4K, HiDPI | Modos ausentes (tope en 2× el arranque) | Lista de modos | Todos los del EDID | Monitor ultrawide: modo nativo | FBR | hecho 625117e (tabla llena: se quedan los modos mayores y más rápidos, nunca se cae el preferido; test_core) ·; K1 reinicio6 (NVGFB 0.1.11): OK, 0 pánicos/Xid | P2 |
| C-164 | 2.0.0 / 1.15 | — | Escala a 72 dpi; "TV de 30 pulgadas" | `DisplayHorizontalImageSize`/`DisplayVerticalImageSize` | Tamaño físico del EDID | Acerca de este Mac: pulgadas correctas | FBR | comprobado: ya funcionaba (el EDID completo llega a IODisplay: test_core `nvgfb_edid_block`; K1 `k1-results/rot-negro-20261214/ioreg-display.txt` con 53×30 cm en el EDID; macOS saca el tamaño de ahí) · falta K1 (Acerca de este Mac) | P2 |
| C-165 | 2.0.0 | Fotos, análisis de medios, Ajedrez | Caídas | CB partido en un evento; liberar memoria | Sin caída | Sonda de eventos entre CB | MTL | comprobado: ya funcionaba test_queue 8a–8f y test_sync (partes por evento, ASan/TSan) | P1 |
| C-166 | 2.0.0 | WoW Classic, Firefox WebRender | Shaders rechazados; MSAA mal | Arrays de cube maps; lecturas de buffer acotadas; posiciones MSAA en GPUs sin posiciones programables 1x | Como Apple | Sonda cube array | MTL | comprobado: ya funcionaba para cube arrays (test_textures: 12 capas, ida y vuelta y vista cube; air2nvvm muestrea texturecube_array); lecturas acotadas y posiciones MSAA: sin detalle, falta GPU | P2 |
| C-167 | 2.0.0 | Super Resolution, ML largo | Sin memoria | — | — | — | MTL | bloqueado: sin detalle (ni API ni prueba en la referencia); falta GPU | P2 |
| C-168 | 1.15 / 1.14.5 | Juegos Unity 6 | Cuelgue en el primer cuadro | — | — | Arrancar un juego Unity 6 | MTL | bloqueado: la fila no da API ni sonda; hace falta el juego Unity 6 en la GPU | P1 |
| C-169 | 1.15 | — | CPU de WS alta a 4K; scroll lento | Copias de ventana | — | — | ACC | bloqueado: rendimiento sin medida (CPU de WindowServer a 4K); necesita K1 con perfil | P2 |
| C-170 | 1.15 / 1.14.2 | — | Falta 165 Hz; login negro en alta tasa | Modos | — | — | FBR | hecho 625117e (los 165 Hz ya no se caen al llenarse la tabla; rango de timing: 57617de) ·  (login a alta tasa); K1 reinicio6 (NVGFB 0.1.11): OK, 0 pánicos/Xid | P2 |
| C-171 | 1.15 / 1.14.x | Chrome, Edge, Electron, Firefox | GPU apagada dentro del sandbox | Plugin dentro del sandbox de GPU | Funciona en sandbox | WebGL con sandbox activo | MTL | hecho en parte (WEBGL: Firefox OK) | P1 |
| C-172 | 1.15 | Fotos | Líneas verdes al escalar | `VTPixelTransferSession` | Escalado correcto | Escalar NV12 a mitad: sin líneas | VID | sonda 5b73281 (`metal/video/gpu/pixel_scale_probe.m`) · falta K1 (VideoToolbox escala con Metal: corre en la GPU) | P2 |
| C-173 | 1.14.5 | Chromium WebGL | WebGL apagado | Consulta de memoria bloqueada por el sandbox | Respuesta sin acceso privilegiado | `recommendedMaxWorkingSetSize` en sandbox ≠ 0 | MTL | comprobado por lectura: recommendedMaxWorkingSetSize = nvg_device_working_set (presupuesto de Vulkan, sin IOKit privilegiado); en sandbox: falta GPU | P2 |
| C-174 | 1.14.2 | SecurityAgent, Installer | Caídas | — | — | — | ACC | =A5 | P1 |
| C-175 | 1.14.2 | Safari, análisis de fotos | Salen en una comprobación de GPU | Propiedades del device | Respuestas completas | Volcado de propiedades: ninguna nil | MTL | comprobado por lectura (name, architecture, counterSets no nil); sonda nvgmetal_reflect b46278a, falta GPU | P1 |
| C-176 | 1.14.0 | — | Pantalla en DPMS no se apaga | DPMS | Apagar de verdad | — | FBR | =F19 | P2 |
| C-177 | 1.14.0 | — | Sin imagen tras cambiar de entrada | Hotplug | Recuperar | Cambiar entrada del monitor y volver | FBR | comprobado: ya funcionaba (test_core: desconexión confirmada → CHANGED_ACTIVE; reconexión → CHANGED_CONNECTION y gHotplug enciende al estar oscuro) · falta K1 | P2 |
| C-178 | 1.12 | Texto en vivo | Caída en Vulkan | — | — | Live Text sobre una imagen | MTL | bloqueado: sin detalle (ni API ni prueba en la referencia); falta GPU | P2 |

**No aplica en bloque (≈295 entradas sin fila):** instalador, actualizador, desinstalador y firma (≈70, todas las series);
la app de instalación para Mac/Windows, EFI, ACPI, USB y Apple ID (≈85, sobre todo 1.x y 2.0.x–2.9); otras GPUs (AMD,
Intel, Kepler, Maxwell/Pascal, kits de macOS 10.7–14, APUs: ≈30, 2.0.x–3.4); portátiles (híbridos, brillo, teclado,
RTD3, energía: ≈20); audio HD/HDMI (≈15, fuera de estas áreas, ver U1–U3); IA local/CUDA sobre NVK, traductor ARM,
`.ipa` (≈15); contratos de NVK/Mesa/NAK (memoria de comandos, slabs, ZCULL, compilador; ≈20); licencias, documentación y
diagnósticos de envío de logs (≈40).

### Selectores (SEL-…)

| ID | Origen | App(s) | Síntoma | API / selector / intrínseco | Comportamiento esperado | Prueba | Área | Estado en xnu-nvg | Prio |
|---|---|---|---|---|---|---|---|---|---|
| SEL-001 | selector | Motores que construyen el vertex descriptor por reflexión | Atributos de vértice vacíos | `-[MTLFunction vertexAttributes]`, `stageInputAttributes`; `MTLVertexAttribute`/`MTLAttribute`: `attributeIndex`, `attributeType`, `isActive`, `isPatchData`, `isPatchControlPointData` | Objetos con índice, tipo y estado de cada atributo | `vertexAttributes` de una función vertex con 3 atributos: 3 objetos con índices y tipos | MTL | hecho c92488d (frontal: falta compilar en Mac/GPU) | P1 |
| SEL-002 | selector | Apps que codifican argument buffers por reflexión | Reflexión incompleta | `MTLPointerType`: `dataSize`, `elementIsArgumentBuffer` (+ SPI `elementIsIndirectArgumentBuffer`, `elementTypeDescription`, `isConstantBuffer`, `builtInArguments`) | Tipos de puntero con su tamaño y si apuntan a un argument buffer | Reflexión de `device Args* a [[buffer(0)]]`: `elementIsArgumentBuffer` = YES | MTL | hecho e13eb5f (`nvg_reflect_arg_pointer`/`member_pointer`, test_args; bufferPointerType y pointerType con elementIsArgumentBuffer, dataSize, alignment); SPI de MTLPointerType sin responder; falta GPU (nvgmetal_reflect) | P2 |
| SEL-003 | selector | Frameworks (MPS, Core ML, CA) | Respuestas 0/nil por la red de reenvío | SPI de información del device: `gpuCoreCount`, `dedicatedMemorySize`, `isQuadDataSharingSupported`, `tileSizeWithTextureType:pixelFormat:sampleCount:`, `getTimestampFrequency`; público `areBarycentricCoordsSupported` | Respuestas reales de la tarjeta (SM, VRAM, frecuencia de timestamps; barycentrics = la claim) | Llamar a cada uno: ≠ 0 donde la GPU lo tiene | MTL | hecho 36e83f1 (gpuCoreCount = SMs de VK_NV_shader_sm_builtins, dedicatedMemorySize = heap device-local, getTimestampFrequency = 1e9/timestampPeriod, areBarycentricCoordsSupported = claim BARYCENTRICS); isQuadDataSharingSupported sin anunciar (sin claim medida) y tileSizeWithTextureType: sin respuesta (sin memoria de tile); falta GPU | P2 |
| SEL-004 | selector | Compilador de Metal de Apple, GL de Apple | Llamadas SPI sin respuesta | SPI de compilación: `getComputeFunctionId:compilerOptions:compilerOptionsSize:`, `getComputeFunctionId:function:compilerOptions:compilerOptionsSize:`, `newTranslatedDriverCompilerOptions:compilerOptionsSize:`, `freeTranslatedDriverCompilerOptions:compilerOptionsSize:`, `newFunctionWithPluginData:bitcodeType:`, `reserveResourceIndicesForResourceType:indices:indexCount:`, `resourcePatchingTypeForResourceType:`, `newComputePipelineStateWithDescriptor:completionHandler:`, `newExternFunctionWithName:`, `importedLibraries`, `reflectionWithOptions:`, `computeVariantWithCompilerOutput:pipelineStatisticsOutput:`, `initWithCompilerOutput:device:pipelineStatisticsOutput:`, `pluginReturnData` | Responder lo que Metal.framework espera o rechazar con error | Registrar en K1 cuáles llegan a la red SPI-STUB | MTL | =M38 (lista concreta para la red de reenvío) | P2 |
| SEL-005 | selector | GL de Apple sobre Metal | Ancho de línea ignorado | SPI `setLineWidth:` del render encoder | Ancho 1 aceptado; otros registrados | GL con `glLineWidth(1)`: sin aviso | GL | hecho 3a22f72 (`setLineWidth:`: 1 como Metal, otros se registran una vez; tests/test_gl_spi_selectors.py) · falta K1 | P3 |
| SEL-006 | selector | — | SPI menores | `swizzleKey`, `isWriteComplete`, `newBufferWithDescriptor:`, `initWithDescriptor:`, `newMotionEstimationPipelineWithDescriptor:`, `tags` | Responder o rechazar con error, nunca 0 silencioso | — | MTL | comprobado: ninguno responde 0 en silencio (no se anuncian: el device registra la pregunta y Metal lanza unrecognized selector); sin llamadas registradas en K1; responderlos pide firmas SPI no documentadas: bloqueado, falta K1 | P3 |
| SEL-007 | selector | — | — | `MTLSharedEvent`: `signaledValue`, `setSignaledValue:`, `notifyListener:atValue:block:`, `newSharedEventHandle`, `waitUntilSignaledValue:timeoutMS:` | — | — | MTL | no aplica: nuestros eventos compartidos son los de Apple (`NVGMTLSync.m`); GPU =M19 | — |
| SEL-008 | selector | — | — | 56 selectores `MTL4*` (cola, CB, encoders, compilador, counter heaps, argument tables) y `newMTL4CommandQueue*`, `newCompilerWithDescriptor:error:`, `newCounterHeapWithDescriptor:error:`, `sizeOfCounterHeapEntry:`, `queryTimestampFrequency`, `newArchiveWithURL:error:`, `newCommandBuffer` | — | — | MTL | no aplica: macOS 26 (=M34) | — |
| SEL-009 | selector | — | — | 49 selectores de MetalFX de macOS 26: interpolador de cuadros (`deltaTime`, `fieldOfView`, `nearPlane`, `uiTexture`…) y escalador con eliminación de ruido (`normalTexture`, `roughnessTexture`, `diffuseAlbedoTexture`, `worldToViewMatrix`…) | — | — | MTL | no aplica: macOS 26 (=M35) | — |
| SEL-010 | selector | Juegos con MetalFX temporal | — | Desplazamientos de contenido del escalador temporal (`colorContentOffsetX/Y`, `depthContentOffsetX/Y`, `motionContentOffsetX/Y`, `outputOffsetX/Y`, `reactiveMaskContentOffsetX/Y`, `reactiveMaskTextureUsage`) | — | — | MTL | =M35 (no están en el SDK 15; comprobar antes de hacer nada) | P3 |
| SEL-011 | selector | Apps para macOS 26 | — | Altas de Metal en macOS 26: `newTextureViewWithDescriptor:`, `requiredThreadsPerThreadgroup`, `requiredThreadsPerTileThreadgroup`, `requiredThreadsPerObjectThreadgroup`, `requiredThreadsPerMeshThreadgroup`, `setDepthTestMinBound:maxBound:`, `setColorAttachmentMap:`, `sparseTextureTier`, `renderCommandEncoderWithDescriptor:options:` | — | — | MTL | no aplica: API de macOS 26 (Sequoia 15.8.3 no la expone) | — |
| SEL-012 | selector | MPS, gestión de memoria | — | `globalTraceObjectID`, `isComplete`, `waitUntilComplete`, `protectionOptions`, `setProtectionOptions:`, `setOwnerWithIdentity:`, `setResponsibleProcess:`, `userDictionary` | — | — | MTL | hecho (añadidos en tiempo de ejecución: `NVGMTLDevice.m`, `NVGMTLCommands.m`) | — |

### Intrínsecos AIR (AIR-…)

| ID | Origen | App(s) | Síntoma | API / selector / intrínseco | Comportamiento esperado | Prueba | Área | Estado en xnu-nvg | Prio |
|---|---|---|---|---|---|---|---|---|---|
| AIR-001 | AIR + 2.6.6 | Darkest Dungeon II | Shaders rechazados | `air.map_screen_to_physical_coordinates`, `air.map_physical_to_screen_coordinates` | Sin mapas de tasa (`newRasterizationRateMapWithDescriptor:` devuelve nil, =M21): devolver la coordenada sin cambio | Fragment que llama a `map_screen_to_physical_coordinates`: compila y devuelve su entrada | AIR | hecho bfcba41 (check_air_rows; falta GPU) | P1 |
| AIR-002 | AIR + 2.6.5 | Civilization VI (sombras) | Shader rechazado | `air.gather_compare_depth_2d[_array]`, `_cube[_array]` | Gather con referencia (NVVM `tex.gather.compare`) | `depth2d::gather_compare` con y sin offset: 4 resultados de comparación correctos | AIR | hecho bfcba41 (check_air_rows; firma inferida; falta GPU) | P1 |
| AIR-003 | AIR | Juegos con lecturas de profundidad | Shader rechazado | `air.read_depth_2d[_array/_ms/_ms_array]`, `_cube` | `depth2d::read()` como lectura de texel | Kernel que lee un `depth2d` con `read()`: valor exacto | AIR | hecho bfcba41 (2d/_array/_ms; cube sigue sin medir; falta GPU) | P1 |
| AIR-004 | AIR | Shaders con trigonometría en π | Shader rechazado | `air.sinpi`, `air.cospi`, `air.tanpi` (+ `fast_`) | Precisión Metal (tabla de ULP) | Kernel con `sinpi/cospi/tanpi` en 1M valores: dentro de ULP | AIR | hecho 8a5aa42 (ULP CPU dentro de tabla 8.1; falta GPU) | P1 |
| AIR-005 | AIR | Shaders científicos, CI | Shader rechazado | `air.acosh`, `air.asinh`, `air.atanh` (+ `fast_`) | Precisión Metal | Igual que AIR-004 | AIR | hecho 8a5aa42 (ULP CPU dentro de tabla 8.1; falta GPU) | P1 |
| AIR-006 | AIR | Shaders que usan `sincos` | Shader rechazado | `air.sincos` (+ `fast_`) | Seno y coseno a la vez | Kernel con `sincos(x, c)`: ambos dentro de ULP | AIR | hecho bfcba41 (check_air_rows, test_math sincos; falta GPU) | P1 |
| AIR-007 | AIR | Shaders de geometría | Shader rechazado | `air.distance` (+ `fast_`) | `length(a - b)` con precisión Metal | Kernel con `distance()`: igual a `length(a-b)` | AIR | hecho bfcba41 (check_air_rows; falta GPU) | P1 |
| AIR-008 | AIR | Compute entero | Shader rechazado | `air.mad_hi`, `air.max3`/`air.min3` enteros (`.s`/`.u`) | Semántica de MSL | Kernel con `mad_hi`, `max3(int)`: valores exactos | AIR | hecho 554b461 (check_air_rows rowIntOps; firma inferida; falta GPU) | P2 |
| AIR-009 | AIR | Compute con SIMD | Shader rechazado | `air.simd_shuffle_rotate_up/down`, `air.quad_shuffle_rotate_*`, `air.simd_shuffle_and_fill_up/down` | Rotación y relleno entre lanes | Kernel con cada uno: lanes esperadas | AIR | hecho c89851f (check_air_rows rowSimdRotate; and_fill con firma real de QuartzCore, rotate inferida; falta GPU) | P2 |
| AIR-010 | AIR | Fragment con derivadas/SIMD | Shader rechazado | `air.simd_is_helper_thread` | Verdadero en hilos auxiliares de cuádrupla | Fragment en triángulo pequeño: helpers marcados | AIR | bloqueado: falta medir cómo baja NVIDIA gl_HelperInvocation (el oráculo CPU necesita las bibliotecas 620.70.06, que no están en la nube) y falta GPU | P2 |
| AIR-011 | AIR | MPS, MLX, kernels de ML | Shader rechazado | `air.simdgroup_async_copy_1d/2d`, `air.wait_simdgroup_events`, `air.get_null_simdgroup_event`, `air.is_null_simdgroup_event` | Copia device↔threadgroup síncrona (correcta) con eventos triviales | Kernel con `simdgroup_async_copy` 2D: datos exactos en threadgroup | AIR | hecho fe4c3d4 (check_air_rows rowAsyncCopy: NVVM en CPU, 1d y 2d con clamp a cero/borde; firma inferida; falta GPU) | P2 |
| AIR-012 | AIR | Compute | Atributo no reconocido | `air.quadgroups_per_threadgroup`, `air.dispatch_simdgroups_per_threadgroup`, `air.dispatch_quadgroups_per_threadgroup` | Valores derivados del tamaño de grupo (32 lanes/simdgroup) | Kernel que escribe los tres: valores esperados | AIR | parcial 554b461: quadgroups_per_threadgroup hecho; dispatch_simdgroups/quadgroups_per_threadgroup bloqueado: el tamaño de grupo del dispatch no llega al shader cuando la rejilla es menor que un grupo (empuje de 48 B lleno; la variante de borde solo conoce su tamaño local): hace falta pasarlo desde nvg_compute_dispatch_threads | P2 |
| AIR-013 | AIR | MSAA a mano | Entrada de fragment sin leer | `air.sample_mask_in` (máscara de cobertura de entrada) | Máscara de cobertura real | Fragment MSAA 4x que escribe `sample_mask_in`: bits según cobertura | AIR | bloqueado: la lectura de la cobertura de entrada (gl_SampleMaskIn) no está medida en NVIDIA (hoy solo air.sample_mask de salida, write.coverage); falta el oráculo CPU con las bibliotecas 620.70.06 y GPU | P2 |
| AIR-014 | AIR | Mesh shaders | Rechazo | `air.set_primitive_culled_mesh` | Primitiva descartada | Mesh que descarta la mitad: mitad dibujada | AIR | bloqueado (va con M11): la escritura de gl_CullPrimitiveEXT de NVIDIA no está medida (pb35 midió mesh sin cull); falta GPU | P2 |
| AIR-015 | AIR + 2.3.6 | Login, Spotlight, iconservices, Dock | Pipelines perdidos | `air.visible_function_reference(s)`, metadatos `air.function_groups`, `air.get_size_visible_function_table`, `air.is_null_visible_function_table` | Referencias desactivadas por function constants no rechazan; tamaño/nulidad de tablas | Biblioteca con `[[visible]]` desactivada por FC: compila | AIR | =M5 (faltan estas familias) | P1 |
| AIR-016 | AIR | Juegos con varias pasadas de profundidad | Z-fighting entre pasadas | Atributo `air.invariant` de la posición | Posición invariante entre pipelines | Dos pipelines con el mismo vertex `[[invariant]]`: depth idéntico | AIR | bloqueado: [[invariant]] se acepta y la posición se traduce igual que sin él (comprobado a mano sobre metaltest compileVert); que NVIDIA dé la misma profundidad en dos pipelines depende de su compilador: falta GPU | P2 |
| AIR-017 | AIR | G-buffers empaquetados | Shader rechazado | `air.unpack.unorm.rgb10a2`, `air.unpack.unorm.rg11b10f`, `air.unpack.unorm.rgb9e5`, `air.pack.unorm.rgb10a2` | Empaquetado de MSL | Ida y vuelta de 1000 valores: exactos | AIR | hecho 8dc2802 (check_air_rows rowPack: NVVM en CPU, 8,4 M palabras exactas; firma inferida; falta GPU) | P2 |
| AIR-018 | AIR | ML (bfloat) | Shader rechazado | `air.convert.*.bf16` (MSL 3.1 `bfloat`) | Conversión con redondeo de MSL | Kernel float↔bfloat: bits esperados | AIR | hecho 691ac4b (check_air_rows rowBf16: NVVM en CPU, 17 M entradas al bfloat más cercano; firma inferida; falta GPU y medir si el lector NVVM acepta el tipo bfloat) | P2 |
| AIR-019 | AIR | ICB codificados por GPU | Rechazo | 16 familias `air.*_render_command` / `air.*_compute_command` (set_pipeline_state, set_vertex/fragment/object/kernel_buffer, draw_(indexed_)primitives, concurrent/serial_dispatch_threads(groups), set_barrier, set_threadgroup_memory_length, reset) | Codificar comandos desde GPU | — | AIR | =M12 (fase 2) | P2 |
| AIR-020 | AIR | Ray tracing con funciones de intersección | Rechazo | `air.accept_intersection`, `air.continue_search`, `air.set_(buffer_)intersection_function_table`, consultas de `instance_acceleration_structure`, desplazamientos de tablas por instancia/geometría, variantes de `air.intersect` con curvas, movimiento, límites extendidos, multinivel y `intersection_function_buffer` | — | — | AIR | =M36 (en pausa) | P3 |
| AIR-021 | AIR | Juegos portados de iOS | Rechazo | 8 familias de imageblocks (`air.imageblock_data*`, `air.get_imageblock*`, `air.write_imageblock_slice_to_texture`, `air.alias_implicit_imageblock`) | — | — | AIR | =S11 / M14 | P3 |
| AIR-022 | AIR | — | — | Tensores (`air.*_tensor`, 4 familias) | — | — | AIR | no aplica: Metal 4 (macOS 26) | — |
| AIR-023 | AIR | — | — | `air.simdgroup_matrix_16x16x16_(widening_)multiply_accumulate`, tipos f8 | — | — | AIR | no aplica: Metal 4 (macOS 26) | — |
| AIR-024 | AIR | — | — | `air.get_global_id`, `get_local_id`, `get_group_id`, `get_global_size`, `get_local_size`, `get_num_groups` | — | — | AIR | no aplica: built-ins de OpenCL, no de MSL | — |
| AIR-025 | AIR + 2.9/3.1 | Varias | — | Operando extra de atómicos (AIR 2.9), tablas de samplers de programa, struct local leído en helper, lecturas anchas desalineadas | — | — | AIR | =S10 | P1 |

---

## Orden de ataque

NUEVAS por prioridad; dentro de cada una, primero lo que rompe más apps (shaders rechazados enteros y caídas antes que
rendimiento). Todo lo de AIR y MTL se puede empezar en la nube; lo de FBR/ACC/RMP pide K1 para cerrarse.

**P1 (33)**
1. AIR-002 `gather_compare` de profundidad (sombras PCF: Civ VI y muchos motores) y AIR-003 `read()` de texturas depth.
2. AIR-004…AIR-007 matemáticas que faltan (`sinpi/cospi/tanpi`, `acosh/asinh/atanh`, `sincos`, `distance`): un shader
   con cualquiera de ellas se rechaza entero.
3. AIR-001 coordenadas de rate map devueltas sin cambio (Darkest Dungeon II).
4. C-112 arrays de texturas indexados (cada índice su textura) y C-060 lecturas de textura/sampler que no deben
   eliminarse (WebGL, atlas, sombras).
5. C-107 asm inline vacío (ANGLE), C-143 `memset` de structs locales (wgpu), C-113 samplers `constexpr` antiguos,
   C-125 buffers pasados a helpers.
6. C-024 traducción fallida = nil + `NSError`, nunca abort del proceso.
7. C-123 kernel MPS de Lanczos (reproductores de vídeo).
8. SEL-001 `vertexAttributes`/`stageInputAttributes` reales (hoy nil).
9. C-078 heaps automáticos grandes asignados por trozos (VRAM de juegos con RT / frame generation).
10. C-098 escrituras a texturas sRGB; C-081 attachment BGRA con pipeline RGBA; C-099 pipeline incompatible reinicia el
    pase conservando attachments.
11. C-135 vistas de formato sobre texturas de buffer/IOSurface (captura y Screen Sharing en negro).
12. C-117 vista cube sobre 2D array; C-119 reflexión de texturas depth; C-121 copias de mips BCn menores que un bloque; la parte nueva de C-120 (`commandBuffer` de los encoders).
13. C-140 objeto de relleno en bindings muertos; C-141 finalización de CB que no se queda colgada; C-165 CB partido en
    un evento.
14. C-035 cuadro sin destino con la pantalla dormida (WindowServer); C-145 clave de versión en la caché de shaders.
15. C-168 Unity 6 en el primer cuadro; C-175 propiedades del device completas.
16. C-144 `thread_call` de vblank/cursor serializado (FBR, pánico); C-161 VRAM de la pantalla de arranque no repartida.

**P2 (52)** — AIR: AIR-008…AIR-014, AIR-016…AIR-018, C-061, C-064, C-087, C-124, C-127, C-137. MTL: SEL-002, SEL-003,
C-028, C-038, C-066, C-079, C-080, C-097, C-100, C-105, C-114, C-126, C-130, C-142, C-149, C-159, C-166, C-167, C-173,
C-178. FBR: C-047, C-074, C-146, C-154, C-156, C-163, C-164, C-170, C-177. ACC: C-067, C-151, C-157, C-169.
RMP: C-017, C-075. VID: C-172.

**P3 (15)** — MTL: C-006, C-083, C-093, C-094, C-110, SEL-006. ACC: C-045, C-046. AIR: C-073, C-128. FBR: C-054.
GL: C-118, SEL-005. RMP: C-132. VID: C-056.

### NUEVAS por área

| Área | P1 | P2 | P3 | Total |
|---|---|---|---|---|
| AIR | 15 | 16 | 2 | 33 |
| MTL | 16 | 20 | 6 | 42 |
| FBR | 2 | 9 | 1 | 12 |
| ACC | 0 | 4 | 2 | 6 |
| RMP | 0 | 2 | 1 | 3 |
| VID | 0 | 1 | 1 | 2 |
| GL | 0 | 0 | 2 | 2 |
| **Total** | **33** | **52** | **15** | **100** |

Recuento hecho contando las filas de la tabla con estado "NUEVA" (las que dicen "comprobar" cuentan como NUEVA hasta que
se lea o se pruebe el código señalado). C-109 y C-116 remiten a AIR-001/AIR-002 y no se cuentan dos veces.

## Guardia: comprobación de parecido (tanda P1, 17-dic)

`metal/tools/sala_limpia/parecido.sh <árbol externo> <commits…>` compara solo las líneas añadidas por los commits de los
escritores (que no vieron la referencia) con el código fuente de la referencia (C/ObjC/C++/Rust), con
`kernel/accel/tools/clean_room_similarity.py`. No imprime código ajeno. El clon externo se borra al acabar.

Resultado (norm k=24, 15 commits, 1.239 líneas): `air2nvvm.cpp` 0,8 %, `metal_math.c` 0,0 %, `nvg_heap.c` 0,8 %,
`nvg_render.c` 3,5 %, `nvg_texture.c` 5,0 %, `nvg_args.c` 6,7 % (calibración histórica 0–6 %). Valores altos solo en
ficheros mínimos o de prueba: `NVGMTLCommands.m` 1/3 gramas, `test_vertex_attrs.c` 22,7 % (lectura de fichero +
`snprintf` y literales JSON; 7 de esos gramas también están en nuestros tests previos). Identificadores compartidos
fuera de base: solo API pública de Apple/IOKit/libc (`attributeIndex`, `IOServiceMatching`, `SEEK_END`…). Veredicto: sin copia.

## Guardia: comprobación de parecido (tanda P2/P3, 17-dic)

35 commits de los escritores. norm k=24 en código real: `nvg_args.c` 6,4 %, `NVGMTLArguments.m` 7,3 %, `nvg_exec.c` 4,8 %,
`nvg_texture_blit.c` 12,7 % (31 gramas: listas largas de parámetros y un `snprintf`, todo nombres normalizados),
`NVGMTLPresent.m` 21,2 % de 113 gramas (creación de cola `dispatch` serie). Sondas/fixtures 12–17 % (CoreVideo/VT y C
de prueba); `testdata/test_render_store_spv.h` 11/11 son palabras SPIR-V generadas por glslang. Identificadores
compartidos fuera de base: solo API pública (Metal, CoreVideo, VideoToolbox, Vulkan, `__atomic_*`) y palabras comunes.
Veredicto: sin copia.
