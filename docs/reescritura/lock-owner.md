# `kernel/accel/kext/nvga_lock_owner.h`

Escrita desde `host/test_lock_owner.c` y `nvga_cache.cpp`, sin abrir la anterior.

Anota quién tiene el cerrojo de la familia: `struct nvga_lock_owner { owner, depth, pinned }`. Solo lo escribe el hilo
que tiene el cerrojo; otro puede preguntar «¿soy yo?», así que `owner` se lee y escribe con accesos atómicos.
`did_lock`/`will_unlock` cuentan la profundidad (un `will_unlock` ajeno no cambia nada); `pin`/`unpin` marcan «no
soltarlo», anidan y solo valen para el dueño; al soltarlo del todo o cambiar de dueño no queda marca. Se puede soltar
(`may_release`) solo con profundidad 1 y sin marca.
