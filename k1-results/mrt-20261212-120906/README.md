# Validación de #217 (K1 12-dic ~12:10, bundle f7edcec0 inyectado, sin instalar; "antes" = instalado 05:05)
- MRT propio (6 variantes: formatos distintos/iguales, solo un output, máscara 0, blend; drawIndexed strip de 4): 6/6 PASS antes y después; 0 "refused", 0 Xid. No discrimina el parche.
- RenderBox path_exterior_vertex+fragment (2 adjuntos, color1 BGRA8/RGBA16F/R8/R16F/RG16F, stencil8, buffers a cero): pipeline ok y draw completo antes y después; 0 refused, 0 Xid.
- MetalTest sin metalfx, caché vacía: 41 PASS, 0 FAIL, 7 UNSUPPORTED. Escena 20 s: 173,4 y 156,5 FPS.
- Arranque actual (12:04), bundle 05:05: Xid 69 en ControlCenter a las 12:06:14.903 SIN ningún "refused the fresh keys"; a las 12:06:14.188 "precondition failure" de RenderBox junto a "binary archive ... archive.metallib is not an NVGMetal binary archive".
