# reinicio36: llena.sh con NVGMetal aparte de 7ffdf0eec, sin instalar

2026-12-26 17:11–17:23, NVGMETAL_BUNDLE al bundle aparte (NVGMetal UUID 186BE10F…); vmmap: 105 de 105 muestras cargan NVGMetal y libnvg_abi del bundle aparte. Registros en github.com/TheFormidable/k1-results (reinicio36-llena-abi2). 0 Xid, WindowServer 161.

- 0 datos erróneos en todas las fases.
- render: 0 caídas; con la VRAM llena rechaza («NVGMTLDevice refused», «no GPU device»); los «otros fallos» son esos rechazos (FAIL pipeline triangle).
- tile: 0 caídas; juntas sin dispositivo («no device»).
- texturas: 4 caídas (2 juntas, 2 juntas sin freno), todas SIGSEGV en 0x590: NVGMTLLinearRequirementsReport + 140 ← ws_sections + 20239 ← main.
