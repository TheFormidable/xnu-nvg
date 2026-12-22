# reinicio19: paquete compilado sin instalar (22-dic)

REINICIO19 PASS en build/reinicio19-usb, compilado desde f28bbf2f (PAQUETE PASS, todos los KEXT_UNDEF PASS).

| Pieza | sha256 (8) | Frente a reinicio18 |
|---|---|---|
| XnuNvgRM | 51dc227f | igual |
| NVGDisplay | 0e55c356 | igual |
| NVGFramebuffer | 1405ddba | nuevo (arreglo del EDID) |
| NVGAccelerator | 3b70d690 | igual |
| NMHDA | 509e70af | vuelve (de build-audio-pantalla) |
| NVGMetal | c0248c8c | nuevo |
| libnvg_abi | e1cb136c | nuevo |
| NVGGL | 11242c85 | nuevo |
| NVGVideoDecoder | 267dfb21 | |

## Pruebas sobre el instalado (reinicio18), cargando este bundle sin instalar
- Sondas: k1-results/sondas-20261222-155918, 53 PASS, 0 FAIL, 0 SKIP.
- pruebas-1601/:
  - parallel_ds: PASS.
  - iq3_tab: PASS.
  - gemv_parity: 117 PASS, 0 FAIL. Con candidato19 y con el instalado daba 51 FAIL.
- 0 Xid en todas. Cerrojo tomado prueba a prueba y caché de pipelines apartada en cada una.
- La 80 (compilación de shaders) no aplica sin instalar: lee el registro del driver instalado.

## Comprobado sin instalar
- bash -n tools/reinicio19.sh y tools/reinicio19_instalar.sh: OK.
- build/reinicio18-usb existe.
- /Library/Extensions/NVGFramebuffer.kext se puede leer (Mach-O, 212800 bytes).
- tools/reinicio19_instalar.sh no se ha ejecutado.
