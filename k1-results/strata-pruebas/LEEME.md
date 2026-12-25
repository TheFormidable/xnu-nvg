# Pruebas de Strata (25-dic 04:18-04:35, reinicio28: NVGAccelerator 63C0A3B4)

Sin clics (sin permiso de control): carga del modelo y generación por la API local de la app, capturas del sistema
(solo en el Mac), «negro» = puntos negros por mil de la pantalla (0-7 normal, 105 con la franja negra). Xid: 0.

| Caso | Resultado |
|---|---|
| A, normal: cargar Qwen4-35B AD-Uncensored IQ2_XXS | negro en 4 de 4 cargas, sin tocar ratón ni teclado |
| A: abrir 5 veces sin cargar modelo | 0 negros |
| A: cambiar a Finder y volver con el negro en pantalla | se quita (3 capturas de vuelta, 0 negro) |
| A: generar 300 tokens, dos veces | genera, 41,2 t/s; el negro siguió hasta cambiar de app |
| B: WebKitDebugAcceleratedDrawingEnabled=false, 3 cargas con generación | 0 negros en 3 de 3 |

- La franja negra es la primera columna de teselas de 512 px a la derecha de la barra lateral.
- El ajuste se borró al acabar (no existía antes).
- lsof: strata-desktop tiene NVGMetal y NVGGL; en WebKit.GPU y WebContent no salió ninguna biblioteca gráfica del filtro.
  WebKit.GPU sigue sin poder cargar NVGMetal (error 59).
- No verificado: recorrer las vistas, chat desde la ventana y todo lo que pide clics. Sin volcado de planos (sin sudo).
