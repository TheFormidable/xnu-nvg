# Decisiones tomadas mientras Isaac duerme (desde 22-dic 09:30Z)

> **Histórico** (archivado el 24-dic-2026, antes en `docs/DECISIONES-22DIC.md`). Registro de su fecha; no describe el estado actual. Estado vigente: [README](../../README.md) y [PENDIENTES](../../docs/PENDIENTES.md).

Regla de Isaac: ante una decisión suya se toma la opción recomendada y queda anotada aquí.
No entra en la regla (espera a Isaac): instalar, reiniciar, activar cosas en el Mac, borrar datos o ramas,
publicar versiones o licencia, y todo lo irreversible.

## Resumen

De D1 a D28 todo es reversible: lo irreversible no se decide, queda en «Pendientes de Isaac».

| N.º | Hora (Z) | Decisión | ¿Reversible? |
|---|---|---|---|
| D1 | 22-dic 08:27 | No reintentar NMHDA; fuera del instalador v0.1.0 | Sí |
| D2 | 22-dic 09:31 | PolyStrata en Mac Intel evita solo lo que NVGMetal no compila | Sí |
| D3 | 22-dic 09:31 | Dejar la diferencia de redondeo del kernel CPU de 8 filas | Sí |
| D4 | 22-dic 09:32 | reinicio18: reconstruir solo NVGAccelerator y NVGMetal | Sí, antes de instalar |
| D5 | 22-dic 09:32 | reinicio18: NMHDA fuera, vuelve SimpleHDA | Sí, antes de instalar |
| D6 | 22-dic 09:32 | reinicio18: sondas en GPU antes de instalar | Sí |
| D7 | 22-dic 09:32 | reinicio18: vuelta atrás a build/reinicio17-usb | Sí |
| D8 | 22-dic 09:33 | Audio: activar NMHDA en 4 pasos anotados en NVRAM (lo activa Isaac) | Sí (el plan); un cuelgue no se evita |
| D9 | 22-dic 09:33 | Audio: NMHDA fuera de reinicio18 (confirma D5) | Sí, antes de instalar |
| D10 | 22-dic 09:33 | Audio: reintento de NVGFramebuffer guardado como parche sin aplicar | Sí |
| D11 | 22-dic 09:34 | Audio: activar el snoop de DMA antes de arrancar el controlador (sin probar) | Sí |
| D12 | 22-dic 09:34 | PC3: dejar el diseño escrito y medir el coste del blit antes de programar | Sí |
| D13 | 22-dic 09:40 | CUDA: conectar solo libcupti; nvperf sin conectar | Sí |
| D14 | 22-dic 09:40 | CUDA: verificar en un runner Intel de GitHub, sin GPU | Sí |
| D15 | 22-dic 09:40 | CUDA: libstdc++, libgcc_s y zlib de conda-forge | Sí |
| D16 | 22-dic 09:40 | Limpieza: traer a la rama de trabajo polystrata-repros, hdmi-replug y rectángulos | Sí |
| D17 | 22-dic 09:40 | Limpieza: omitir `kernel-ws.txt` | Sí |
| D18 | 22-dic 09:40 | Limpieza PC11: solo mover las pruebas a `native/tests` | Sí |
| D19 | 22-dic 09:40 | Limpieza PC2 y PC10: sin más cambios | Sí |
| D20 | 22-dic 09:42 | Optimización: hechos los puntos 1 a 6 (la tarjeta recomendaba 1 a 3; ver nota) | Sí |
| D21 | 22-dic 09:53 | Fusionar los arreglos del traductor para PolyStrata sin validar en GPU | Sí |
| D22 | 22-dic 09:53 | Safari con GPU como prueba opt-in en reinicio18 | Sí |
| D23 | 22-dic 10:23 | Límite de 60 s por compilación de shader y reintento sin optimizar | Sí |
| D24 | 22-dic 15:15 | El arreglo del pánico de NMHDA queda fuera de reinicio18 | Sí, antes de instalar |
| D25 | 22-dic 15:57 | reinicio18 sale de `96381ab1` sin esperar el arreglo de gemv | Sí, recompilando |
| D26 | 22-dic 16:33 | No compilar todo sin optimizar por los fallos de gemv; reinicio18 lleva `e6508f5f` | Sí, recompilando |
| D27 | 22-dic 16:38 | PolyStrata: probar un modelo real con CUDA en la 5050 | Sí |
| D28 | 22-dic 21:32 | Tanda rápida por defecto; lo largo en `pruebas --larga` | Sí |

## Pendientes de Isaac (no se deciden solos)

Arrastrados de antes de esta noche, según las notas del proyecto:

- Licencia: no hay `LICENSE` en la raíz. Recomendado: Apache-2.0 + GPL-3.0 + NOTICE, pidiendo excepción al autor de la referencia.
- Primera versión publicada: recomendado sin binarios NVIDIA y tras probar `xnvg` en el Mac.
- Identidad del proyecto: elegir 1 de las 3 propuestas antes de aplicarla.
- Purga en GitHub Support de las capturas borradas del historial (aún visibles por SHA antiguo y en `refs/pull/285` y `286`).
- Borrar las ramas `cuda-libs1`, `cuda-libs2`, `f4-sonda`, `mfx-mask` y `tile-msaa` (ya enteras en la rama de trabajo, según «Limpiar el repositorio»).
- Safari con GPU (`nvgmetal_safari.sh`): pide desactivar Filesystem Protections en el Mac. Decides tú si se hace.

## Registro

### D1 · 22-dic 08:27Z · coordinador · audio HDMI (NMHDA)

- **Pregunta:** el Mac se colgó al activar NMHDA en reinicio17. ¿Qué hacer?
- **Opciones:**
  - A (recomendada): no repetirlo; sacar NMHDA del instalador v0.1.0 y arreglarlo para reinicio18. El audio HDMI sigue sin funcionar.
  - B: reintentar en este mismo arranque. Riesgo de otro cuelgue.
- **Tomada:** A (`5db038b6`, revierte `002169da`).
- **Motivo:** no arriesgar otro cuelgue del Mac.
- **Deshacer:** `git revert 5db038b6` devuelve NMHDA al instalador. Activarlo en el Mac lo decide Isaac.

### D2 · 22-dic 09:31Z · «Portar PolyStrata a Mac Intel» · lo que NVGMetal no compila

- **Pregunta:** ¿cómo correr PolyStrata en Mac Intel mientras NVGMetal no compila parte de sus shaders?
- **Opciones:**
  - A (recomendada): el motor lo evita por defecto (matrices en modo scalar; prompt por la ventana de decodificación).
  - B: exigir variables de entorno puestas a mano. Fácil olvidarlas.
  - C: esperar el arreglo de Metal. PolyStrata quedaría bloqueado hasta entonces.
- **Tomada:** A (repo de PolyStrata, `9dbef2282`, sin probar en el Mac).
- **Deshacer:** `git revert 9dbef2282` en el repo de PolyStrata.

### D3 · 22-dic 09:31Z · «Portar PolyStrata a Mac Intel» · redondeo del kernel CPU de 8 filas

- **Pregunta:** el kernel redondea distinto (también en Linux). ¿Qué hacer?
- **Opciones:**
  - A (recomendada): dejarlo. Los resultados no coinciden bit a bit.
  - B: desactivarlo por defecto (`STRATA_POLY_CPU_IQ8=0`).
  - C: reescribirlo para que coincida bit a bit. Más trabajo.
- **Tomada:** A (sin cambios).
- **Deshacer:** poner `STRATA_POLY_CPU_IQ8=0`, o pedir la reescritura.

Las D4 a D7 son el plan de reinicio18 (hilo «Cerrar el reinicio único»). Instalar y reiniciar sigue siendo cosa de Isaac.

### D4 · 22-dic 09:32Z · qué se reconstruye

- **Opciones:** A (recomendada): solo NVGAccelerator y NVGMetal; XnuNvgRM y NVGDisplay quedan como están instalados. B: todo, con más cambios que vigilar. C: solo NVGMetal, sin el arreglo de Terminal.
- **Tomada:** A.
- **Deshacer:** pedir otra combinación antes de instalar.

### D5 · 22-dic 09:32Z · audio HDMI

- **Opciones:** A (recomendada): NMHDA fuera y vuelve SimpleHDA, salvo que su hilo lo arregle antes. B: dejar en la USB el NMHDA actual, inerte si no se activa.
- **Tomada:** A.
- **Deshacer:** pedir B antes de instalar.

### D6 · 22-dic 09:32Z · antes de instalar

- **Opciones:** A (recomendada): pasar sondas en GPU sobre el bundle sin instalar. B: instalar directamente, sin esa comprobación.
- **Tomada:** A.
- **Deshacer:** instalar sin esperar a las sondas.

### D7 · 22-dic 09:32Z · vuelta atrás

- **Opciones:** A (recomendada): reinstalar `build/reinicio17-usb`. B: volver a reinicio16c, más antigua.
- **Tomada:** A.
- **Deshacer:** usar reinicio16c en su lugar.

### D8 · 22-dic 09:33Z · «audio» · cómo seguir tras el cuelgue

- **Opciones:** A (recomendada): activar NMHDA en 4 pasos, anotando cada uno en NVRAM para saber dónde se cuelga. B: un tiempo límite por software, que no salva de un cuelgue de hardware. C: abandonar el audio HDMI.
- **Tomada:** A. Ejecutar la activación en el Mac queda pendiente de Isaac y puede volver a colgarlo.
- **Deshacer:** no ejecutar los pasos, o pedir B o C.

### D9 · 22-dic 09:33Z · «audio» · NMHDA en reinicio18

- **Opciones:** A (recomendada): fuera, porque la causa del cuelgue se desconoce. B: incluirlo apagado.
- **Tomada:** A. Coincide con D5.
- **Deshacer:** pedir B antes de instalar.

### D10 · 22-dic 09:33Z · «audio» · reintento de NVGFramebuffer para la activación tardía

- **Opciones:** A (recomendada): guardarlo como parche sin aplicar, así reinicio18 no obliga a recompilar NVGFramebuffer. B: aplicarlo ya.
- **Tomada:** A.
- **Deshacer:** aplicar el parche.

### D11 · 22-dic 09:34Z · «Completar audio HDMI y pantalla» · snoop de DMA

- **Opciones:** A (recomendada): activar el snoop de DMA (bits `0x4c`-`0x4e` de la función de audio NVIDIA, como Linux). Es la hipótesis 1 de cinco, ninguna demostrada (`kernel/audio/docs/AUDIO-01-cuelgue.md`). B: no tocar nada hasta tener la marca de NVRAM de un nuevo cuelgue.
- **Tomada:** A (`064f60f5`, sin probar). NMHDA sigue fuera de reinicio18.
- **Deshacer:** `git revert 064f60f5`.

### D12 · 22-dic 09:34Z · «Recuperar la GPU tras un fallo real» · PC3, presentar IOSurface sin el blit de Apple

- **Opciones:** A (recomendada): dejar el diseño escrito (`docs/PC3-PRESENTAR-SIN-BLIT.md`) y medir en el Mac lo que cuesta el blit. B: programarlo ya a ciegas y apagado; no compila en la nube y podría romper NVGGL en el próximo reinicio. C: descartarlo.
- **Tomada:** A (`c41e656a`). La medida en el Mac está por hacer.
- **Deshacer:** pedir B o C; solo hay un documento.

### D13 · 22-dic 09:40Z · «librerías CUDA» · CUPTI

- **Opciones:** A (recomendada): conectar solo `libcupti` (trazado y callbacks). Las métricas de hardware del Profiler API (`nvperf`) no funcionan. B: conectar `nvperf` emulando el `FILE` de glibc; más trabajo y riesgo de cuelgue.
- **Tomada:** A.
- **Deshacer:** pedir B.

### D14 · 22-dic 09:40Z · «librerías CUDA» · verificar sin el Mac

- **Opciones:** A (recomendada): workflow «CUDA en macOS» en un runner Intel de GitHub (compila y pasa pruebas de host, sin GPU: no vale como validación física). B: esperar a tener el Mac.
- **Tomada:** A.
- **Deshacer:** quitar el workflow.

### D15 · 22-dic 09:40Z · «librerías CUDA» · libstdc++, libgcc_s y zlib

- **Opciones:** A (recomendada): paquetes de conda-forge verificados con SHA-256. B: puentes propios a las del sistema.
- **Tomada:** A.
- **Deshacer:** pedir B.

### D16-D19 · 22-dic 09:40Z · «Limpiar el repositorio» (`3cb47dd2`, `eb7058ec`; ninguna rama borrada)

- **D16, qué ramas traer.** Tomada: `polystrata-repros`, `hdmi-replug` y rectángulos; no `prueba-firma` (temporal) ni `audio/NMHDA` viejos (superados). Otra: traer todo. Deshacer: revertir lo traído o traer el resto, las ramas siguen.
- **D17, `kernel-ws.txt`.** Tomada: omitirlo (log de sistema sin filtrar; sigue en su rama). Otra: incluirlo. Deshacer: traerlo de su rama.
- **D18, PC11.** Tomada: solo las pruebas a `native/tests`; `air2nvvm.cpp` sin partir (otros hilos lo editan) y los `.py` sin mover (rutas del Mac). Otra: hacerlo ya. Deshacer: pedirlo.
- **D19, PC2 y PC10.** Tomada: sin más cambios porque alteran el comportamiento. Otra: borrar ya los opt-in. Deshacer: pedirlo.

### D20 · 22-dic 09:42Z · «auditoría de optimización»

- **Opciones de la tarjeta:** A (recomendada): puntos 1, 2 y 3. B: solo 2 y 3 (solo scripts). C: todo, 1 a 6.
- **Tomada:** 1 a 3 antes; ahora ccache para RM/UVM y 4 a 6 (`af8a1a4`, sin Mac ni GPU).
- **Nota:** el hilo informa «se tomó la recomendada», pero 4 a 6 iban solo en la opción C.
- **Detalle:** 4) modo «sondas DIR» sin instalar (otra: instalar el bundle suelto, descartada por la norma de un solo reinicio). 5) los eventos con éxito van solo al anillo y los fallos se imprimen igual (otra: dejarlo). 6) registros de más de 2 MB comprimidos en `.gz` sin reescribir historial (otras: borrarlos o moverlos a otro repositorio).
- **Deshacer:** `git revert af8a1a4` (quita ccache y 4 a 6).

### D21 · 22-dic 09:53Z · «Superar el Metal de la referencia» · arreglos del traductor para PolyStrata

- **Opciones:** A (recomendada): fusionar ya `0x1204` y `exp2`/MUFU en la rama de trabajo para que entren en reinicio18; se prueban en GPU antes de instalar (D6). B: dejarlos en rama aparte hasta validarlos.
- **Tomada:** A. **Sin validar en GPU.**
- **Deshacer:** revertir esos commits antes de compilar reinicio18.

### D22 · 22-dic 09:53Z · «Superar el Metal de la referencia» · Safari con GPU

- **Opciones:** A (recomendada): prueba opt-in en el Mac para reinicio18. B: seguir sin GPU en Safari.
- **Tomada:** A. Desactivar Filesystem Protections queda pendiente de Isaac.
- **Deshacer:** no ejecutar la prueba.

Además, sin decisión: carrera corregida en el runtime (`d11acfaf`).

### D23 · 22-dic 10:23Z · «Superar el Metal de la referencia» · compilación sin fin

- **Contexto:** el optimizador de NVIDIA (niveles 1 a 3) no termina un kernel de PolyStrata; sin optimizar compila en 1 s.
- **Opciones:** A (recomendada): límite de 60 s (`NVG_COMPILE_TIMEOUT`) y reintento sin optimizar, para cualquier app; ese shader corre más lento. B: devolver solo el error a la app. C: compilar siempre sin optimizar; todo más lento.
- **Tomada:** A (`66de9e02`, sin GPU).
- **Deshacer:** cambiar `NVG_COMPILE_TIMEOUT` o `git revert 66de9e02`.

### D24 · 22-dic 15:15Z · «Cerrar el reinicio único» · arreglo del pánico de NMHDA

- **Contexto:** llegó `6ac693b7` (audio en INTx), sin probar.
- **Opciones:** A (recomendada): fuera de reinicio18, va al siguiente. B: meterlo ahora recompilando NMHDA y NVGFramebuffer, y activarlo a mano contigo delante.
- **Tomada:** A. El audio HDMI sigue sin funcionar en reinicio18.
- **Deshacer:** pedir B antes de instalar.

### D25 · 22-dic 15:57Z · «Superar el Metal de la referencia» · fallos de gemv en PolyStrata

- **Contexto:** según ese hilo, 39 de 51 fallos los causa la optimización de NVIDIA; quedan 12, solo en IQ3.
- **Opciones:** A (recomendada): no retener reinicio18; sale de `96381ab1`. B: esperar al arreglo de gemv.
- **Tomada:** A.
- **Deshacer:** recompilar cuando haya arreglo.

### D26 · 22-dic 16:33Z · «Superar el Metal de la referencia» · cómo tratar los fallos de gemv

- **Opciones:** A (recomendada): las apps siguen con optimización de nivel 2 y queda pendiente aislar el patrón que falla. B: compilar todo sin optimizar, con mucha pérdida de rendimiento.
- **Tomada:** A. reinicio18 lleva el commit final `e6508f5f` (sustituye a `96381ab1` de D25).
- **Deshacer:** pedir B y recompilar.

### D27 · 22-dic 16:38Z · PolyStrata · modelo real con CUDA

- **Opciones:** A (recomendada): probar en la 5050 un modelo ya descargado si es compatible; si no, el más pequeño de 8 GB, en `~/xnu-nvg-work/modelos` y solo si sobra disco. B: esperar a que Isaac lo confirme. C: quedarse con los modelos tiny.
- **Tomada:** A.
- **Deshacer:** parar la prueba y, si se descargó algo, borrarlo de `~/xnu-nvg-work/modelos`.

### D28 · 22-dic 21:32Z · «auditoría de optimización» · tanda de pruebas

- **Opciones:** A (recomendada): la tanda corre rápida por defecto y lo largo va en `pruebas --larga` (ventana de 3 min de WindowServer, rendimiento GL y sus interruptores, carga de 10, BGRA de todos los clips). B: dejar la larga por defecto. C: borrar esas partes.
- **Tomada:** A. Una pasada sin `--larga` no cubre esas comprobaciones.
- **Deshacer:** correr `pruebas --larga`, o pedir B.
