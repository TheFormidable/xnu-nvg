# reinicio21: preparación (23-dic, 04:0x local, sobre reinicio20 instalado)

**REINICIO21 PASS** desde 43e64ca6. No se instaló nada.
- NVGMetal.bundle ocupa 4,7 GB y su lista de ficheros es idéntica a la de reinicio20, igual que la de nvggl. NVG_VENDOR_LIKE dejó fuera las 32 bibliotecas que sobraban en vendor-local (LEFT_OUT), sin manifiestos sueltos (INPROC_OPTIONAL_SKIP).
- Kexts (sha256, 8 primeros):
  - XnuNvgRM 77771b35 (nuevo: xnvg-sysmem).
  - NVGDisplay 0e55c356, NVGA 3c97374f y NVGFB 26308630: compilados de HEAD, salen iguales a reinicio20.
  - NMHDA 509e70af.
- Bundles: NVGMetal 9c55ec42, libnvg_abi f52a5f63, NVGVideoDecoder 6ac19466, NVGGL d439998a.
- Sondas sin instalar: 52 PASS / 0 FAIL / 0 SKIP en 102 s, 0 Xid (k1-results/sondas-20261223-040543).
