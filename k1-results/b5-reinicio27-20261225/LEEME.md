# B5 cpu_hold sobre lo instalado (reinicio27, 25-dic, sin fallo de GPU)

- Arranque 25-dic 00:19 local con reinicio27 (compilado desde 74bfd6e0, que contiene 41871918). NVGMetal, libnvg_vulkan
  y libnvg_abi instalados = los de build/reinicio27-usb (SHA-256 iguales); NVGFramebuffer también.
- libnvg_vulkan.dylib instalada exporta nvg_backend_cpu_hold_v1 (libnvg_abi: nvg_vfd_cpu_hold); NVGMetal contiene
  «fault test not run».
- /Users/Shared/xnu-nvg/env.txt: NVG_CRASH_LOG y NVG_HANG_TRACE; sin NVG_RECOVER.
- rebuild_core_probe (cabecera de 9b0962c90, runtime instalado por omisión, sin argumentos), con cerrojo 00:22:40-00:22:42:
  28 checks, 0 failed: PASS; cpu_hold: yes. NVG_CPU_REBIND con rc!=0: 0 de 10; NVG_CPU_HOLD: 0 líneas (solo sale con rc!=0).
- Xid del kernel desde el arranque: 0 antes, 0 después.
