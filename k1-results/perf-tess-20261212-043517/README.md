# Pasada completa sin metalfx_spatial, bundle adc2b6da (#214) inyectado, sin instalar (K1, RTX 5050)
1. normal, caché vacía: 40 PASS, 1 FAIL (tessellation_quad, esperado), 7 UNSUPPORTED
2. NVG_TESSELLATION=1, caché vacía: 41 PASS, 0 FAIL, 7 UNSUPPORTED
3. normal sin vaciar tras (2): 40 PASS, 1 FAIL (tessellation_quad), 7 UNSUPPORTED
storage_texture_write_read y texture_buffer_offsets: PASS en los tres.
