# Rectángulos negros en la app de Claude (22-dic 00:11, reinicio16 sin NMHDA), solo lectura

- Proceso GPU de Claude: pid 553, vivo desde 22:57:53, --gpu-recent-crash-count=0, usa NVGMetal (bundle del reinicio16). No
  escribe nada en el registro unificado, así que su error no se ve. main.log no registra "GPU process gone" en este arranque.
- Sin Xid; NVGA sin rechazos; VRAM libre 6,4 GB de 8; memoria libre 87 %; sin prueba de GPU en marcha a las 00:12.
- No es el cable: faltan capas enteras de una sola ventana y el resto de la pantalla se ve bien.
- Deducido, sin probar: composición en NVGMetal dentro del GPU process. Es el primer arranque bueno con ese bundle.
