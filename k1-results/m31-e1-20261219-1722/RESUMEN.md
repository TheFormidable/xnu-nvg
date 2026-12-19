# M31 / E1 — reinicio13 (2026-12-19 17:22, base ea51ec79)

M31 `bench_eventos 500`, espera larga:
- waitUntilCompleted: GPU 7.0 ms por CB, CPU 6.2 % (< 10 %: el hilo duerme)
- addCompletedHandler: GPU 7.0 ms por CB, CPU 6.6 %

E1 (`nvg-gpu -l 1`, carga `glbench 4000 16000` 17:23:47–17:23:58, 1613 cuadros/s, PASS). `glbench 4000 1500` solo dura 1 s (e1a-1s-*).
- Reposo antes: P8, 262–292 MHz, 12 W.
- Subida: P0 en ≤ 1 s (17:23:48: 2677 MHz, 26 W; luego 2940 MHz, 56 W).
- En carga, a los 4 s la memoria baja a P3 (7001 MHz) con el núcleo a 2940 MHz y 41,5 W; gpu% 14 (glbench está limitado por la CPU).
- Bajada: P5 a los 2 s (17:24:00), P8 a los 8 s (17:24:06), con un pico P0 de 1 s a los 5 s (17:24:03).
- En reposo hay picos P0 aislados de 1 s (17:24:29, 17:24:33), sin carga nuestra.

Xid 0; WindowServer pid 159 antes y después (no se reinició). Todo `motivos` = other(0x400).
