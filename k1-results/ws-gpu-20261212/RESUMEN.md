# Shaders de WindowServer 24H241 en la GPU (K1 12-dic, sin reinicio)

Arnés `metal/shader/ws_gpu/` (proceso de usuario, NVGMetal instalado, RTX 5050). 258 funciones (QuartzCore 161, SkyLight 37, CoreImage 60).

| Pasada | Resultado |
|---|---|
| Pipelines (todas las variantes, 13:06) | 953 trabajos, 0 Xid. Fallan 13 `tile_*` (imageblock, esperado: tienen gemelo) y 4 funciones en algunas variantes por *the driver refused the fresh keys* (vk 1000297000): `fixed_frag_lp{h,f}_cpf` y `fixed_vert_lp{h,f}_gen` con constantes `two`/`only:fc_has_attachment_0` |
| Ejecución 1 (13:09, todas las variantes) | 90/94 OK; 4 cuelgues (Xid 109): `convert_rgb8_to_rgba8_texture` (reproducible, sin bucles: con params=0 sale enseguida → fallo nuestro), `fbs_slice_trilinear`, `fixed_frag_lph_cph` variante `ones` (×2) |
| Ejecución 2 (13:24, 1.ª variante por función, desde el trabajo 94) | 132 OK, 0 cuelgues, 0 Xid propios (los 3 Xid 69 son de ControlCenter). 4 FAIL del arnés: `path_blit_frag{,_eo}_lp{f,h}` leen `[[color(2)]]` y el arnés solo pone 1 adjunto |

Por función: **234/258 validadas en GPU** (pipeline + ejecución). Fuera: 13 tile (gemelo), 2 kernels que cuelgan, 1 variante que cuelga, 4 con claves rechazadas, 4 de fetch sin probar bien.
Pendiente: depurar los 3 cuelgues y las claves rechazadas de `fixed_*`; repetir `path_blit_*` con 3 adjuntos.

Salida de la ejecución 2 (Isaac, Terminal): restarts = rc=3 tras 1724, 1748, 2900, 2924 (los 4 path_blit); RUN OK 132, RUN FAIL 4, RUN - 674.

## ws_hang.sh (13:40 Bogotá, 0 Xid)
- `convert_rgb8_to_rgba8_texture` y `fbs_slice_trilinear` **no cuelgan solos** en ninguna forma de despacho (1, 32, 8x8, 2x2 de 32x8), formato (RGBA16F/RGBA8) ni datos. En ws_gpu el buffer "a cero" compartido se ataba de lectura/escritura y los kernels anteriores dejaban en él su salida (cuentas, strides): los cuelgues eran del arnés. ws_gpu ahora pone el buffer a cero antes de cada trabajo.
- Los 4 `path_blit_*` pasan con 3 adjuntos (fetch de `[[color(2)]]`).
- Total: **238/258** validadas en GPU; fuera 13 `tile_*` (gemelo), 4 `fixed_*` con claves rechazadas en algunas variantes, y 3 pendientes de repetir con el arnés corregido (las dos de arriba y `fixed_frag_lph_cph` variante `ones`).
