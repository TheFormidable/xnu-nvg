# B5 cpu_hold en la tarjeta (25-dic, 41871918, sin instalar, sin fallo de GPU)

Runtime compilado desde 41871918 (native/build_inproc.sh, build_ngi.sh, metal/install/make_bundle.sh) en
~/xnu-nvg-work/b5/hold-41871918/install/NVGMetal.bundle; libnvg_vulkan.dylib exporta nvg_backend_cpu_hold_v1.
Sonda metal/core/tools/rebuild_core_probe.c (núcleo del mismo commit; enlaza también con -framework IOKit -framework
CoreFoundation, que la línea de la cabecera no lleva). Con cerrojo de GPU, 21:04:53-21:05:32 local.

| ejecución | cpu_hold | resultado | NVG_CPU_REBIND rc!=0 | NVG_CPU_HOLD (solo se imprime con rc!=0) |
|---|---|---|---|---|
| --no-hold | no | 26 checks, 2 FAIL (rebuild 1: 3 punteros movidos; rebuild 2: 4) | 4 de 5 (rc=16) | 0 |
| normal | yes | 28 checks, 0 FAIL: PASS | 0 de 10 | 0 |

Xid del kernel: 1 antes, 1 después (el de 17:23, anterior). Salidas: *.out; líneas NVG_CPU_*: *.cpu.txt.
