# Ronda 6 (23-dic 14:43-14:48, reinicio22, 66a6e2bd cargado: kext DF6937C4)

- Strata, 3 cargas con el boton (+redimensionar, descargar): sin negros en las dos primeras; franja negra
  arriba (x>=512) tras la 3a descarga, vista ~14:48.
- "page-off of a small plane": 11 en total desde el arranque (todos registrados, why 2 = GPU); ninguno sobre 0x4d.
- "CPU write of a tile not uploaded again": 77 (76 de la superficie 0x4d, 1 de 0x89), 14:47:20 - 14:48:17;
  22 entre 14:47:55 y 14:48:20. valid=1 (solo VRAM), b=vram_why=2.
- Mecanismo (inferido por coincidencia de horas, no visto en la memoria): alguien marca el tile como escrito
  por la GPU (nvga_dirty, src/nvga_core.c) y desde entonces nvga_cpu_wrote rechaza cada escritura de CPU
  (WebKit escribe sin page-off), asi que la VRAM se queda con el contenido viejo.
- Siguiente paso: registrar en nvga_dirty el pid/ruta que marca planos de tamano tile (queda alguna ruta
  ademas de la transicion de layout) o no marcarla si la GPU no escribio contenido.
