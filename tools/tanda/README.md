# tools/tanda: comprobaciones automáticas del reinicio único

`tools/tanda_final.sh pruebas` es automática (sin sudo ni Enter; termina en TODO BIEN o FALLOS): lanza `tools/tanda/run.sh`, que lanza cada `tools/tanda/NN-nombre.sh` en orden (45-mtl-ws mide mientras corren los demás y, si falla, se repite en reposo). `pruebas --solo 50` repite solo esa. Todo va en un solo K1, después del reinicio.

Cada script tiene que cumplir esto:
- Sin sudo y sin reinicio. No abre apps ni ventanas en pantalla (Isaac está delante); solo sondas offscreen, lecturas de ioreg/sysctl/log o binarios de prueba. Única excepción: 39-acc-f4 (el fallo solo se da si WindowServer compone la superficie: ventana de 256x256 unos 10 s).
- Recibe un argumento: la carpeta de resultados. Deja allí sus ficheros y escribe en stdout líneas `CHECK PASS|FAIL|SKIP <componente> <fila de tools/paridad_pct.py> — detalle`.
- Termina en menos de 5 minutos y nunca se cuelga: pon `timeout` a cada sonda.

Componentes: RMP, FBR, ACC, MTL, AIR, GL, VID. Al acabar, `pruebas` junta las líneas CHECK en `checks.txt`. Con eso se actualizan a mano las notas de GPU de `tools/paridad_pct.py`.

Rápida por defecto; `pruebas --larga` añade `tools/k1_diario.sh` (manual) y lo lento (ventana de 3 min de 45, comparación GL e interruptores de 61, la carga de 10, BGRA de todos los clips a 90 cuadros). Los segundos por script quedan en `progreso.txt` y por sonda en `50-mtl-sondas/tiempos.txt`.
