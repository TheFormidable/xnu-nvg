# kernel/nvgfb/src/nvgfb_vibrance.inc

`static void nvgfb_vibrance_matrix(int vibrance, int m[3][3])`: matriz de saturación en coma fija 16.16 para el CSC de
la capa principal (`color_decorate` en `nvgfb_core.c`). Se incluye antes de su único llamador.

- `vibrance` se limita a [-100, 100]. Ganancia `g = 65536 + vibrance*65536/100` (división entera de C).
- Pesos de luma BT.709 en 16.16: R 13933, G 46871, B 4732 (suman 65536).
- Columnas 0 y 1: `m[f][c] = peso[c]*(65536-g)/65536 + (f==c ? g : 0)` (enteros de 64 bits, truncando hacia cero).
- Columna 2: `65536 - m[f][0] - m[f][1]`, así cada fila suma exactamente 65536.

Prueba: `host/test_vibrance.c` (en `run_host_tests.sh`).
