# PC3: presentar la IOSurface sin el blit de Apple (programado, no validado)

Hoy (`gl/gld/nvggl/nvggl_nvidia.c`, `present_locked`): NVIDIA copia el cuadro a una IOSurface en VRAM (`zc_write`) y
Apple GL lo copia de esa IOSurface al framebuffer 0 de la ventana (`glBlitFramebuffer`). Esa segunda copia es la sobrante.

El drawable de CGL es una superficie de WindowServer a la que NVIDIA no puede escribir, así que quitarla exige que
la ventana muestre nuestra IOSurface directamente: un `CALayer` hijo de la vista con `contents = IOSurface`.

Diseño (apagado; `NVGGL_LAYER=1` para probar):
1. Solo con `NSOpenGLContext` con vista (en CGL puro, pbuffers o CAOpenGLLayer se mantiene el blit).
2. Tres IOSurfaces en rotación; no escribir la que CoreAnimation aún usa (`IOSurfaceIsInUse`).
3. Al presentar, en la cola principal y en una transacción sin animaciones: `layer.contents = superficie`.
4. Geometría: seguir `bounds` y `contentsScale` de la vista; volteado vertical con `contentsFlipped`.
5. Si la vista tiene subvistas u otros contextos, o falla algo, volver al blit.

Riesgos: orden de capas con controles encima, sincronía con `swapInterval`, `glReadPixels(GL_FRONT)`.
Antes de programarlo, medir en el Mac lo que cuesta el blit (NVGGL ya cronometra el present): si es < 0,3 ms a
1080p, no compensa.

## Medida (22-dic)

Logs del 21-dic (Ajedrez, ventana 958x713, ruta IOSurface): el present cuesta 1,2–4,7 ms por cuadro (p50 3,6 ms en
11 tandas de 120 cuadros). Esa cifra junta la copia de NVIDIA a la IOSurface (`zc_write`) y el blit de Apple, que el log
no separaba. Desde este cambio la línea «ms per frame over 120» da el tamaño y, aparte, lo que tarda en la CPU
`glBlitFramebuffer` + `glGetError` de Apple («Apple's blit X ms of it»). Falta instalar NVGGL y leerlo a 1080p.

## Programado (23-dic), no validado físicamente

`NVGGL_LAYER=1` (apagado por defecto). La capa solo se crea presentando desde el hilo principal, con la vista del
`NSOpenGLContext` actual ya respaldada por capa, sin subvistas ni subcapas; en otro caso sigue el blit. Tres
superficies en rotación (sin mirar `IOSurfaceIsInUse`). Sin probar: orientación de la imagen, controles o varios
contextos sobre la misma vista, redimensionar y ritmo de fotogramas. Compila en el Mac de GitHub
(`.github/workflows/nvggl-macos.yml`).
