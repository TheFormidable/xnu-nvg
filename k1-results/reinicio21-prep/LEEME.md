# reinicio21: preparación (23-dic, 04:0x local, sobre reinicio20 instalado)

**REINICIO21 PASS** desde 43e64ca6. No se instaló nada.
- NVGMetal.bundle ocupa 4,7 GB y su lista de ficheros es idéntica a la de reinicio20, igual que la de nvggl. NVG_VENDOR_LIKE dejó fuera las 32 bibliotecas que sobraban en vendor-local (LEFT_OUT), sin manifiestos sueltos (INPROC_OPTIONAL_SKIP).
- Kexts (sha256, 8 primeros):
  - XnuNvgRM 77771b35 (nuevo: xnvg-sysmem).
  - NVGDisplay 0e55c356, NVGA 3c97374f y NVGFB 26308630: compilados de HEAD, salen iguales a reinicio20.
  - NMHDA 509e70af.
- Bundles: NVGMetal 9c55ec42, libnvg_abi f52a5f63, NVGVideoDecoder 6ac19466, NVGGL d439998a.
- Sondas sin instalar: 52 PASS / 0 FAIL / 0 SKIP en 102 s, 0 Xid (k1-results/sondas-20261223-040543).

## Recompilado con a3de20ec y acdb705f (HEAD acdb705f, 04:2x local)
REINICIO21 PASS. Copia anterior en build/reinicio21-base-usb: shasum -c da 33/33 OK y queda sin tocar.
- NVGA 8841de8f. XnuNvgRM 77771b35, NVGDisplay 0e55c356, NVGFB 26308630 y NMHDA 509e70af no cambian.
- NVGMetal 542b2226, libnvg_abi 328afb06, NVGGL b05deb25, NVGVideoDecoder 9d5cdadf. Los hashes de los bundles cambian en cada compilación, aunque NVGMetal.bundle sigue en 4,7 GB y con los mismos ficheros que reinicio20.
- shasum -c del paquete nuevo: 33/33 OK.
- Sondas: 52 PASS / 0 FAIL / 0 SKIP en 104 s, 0 Xid (k1-results/sondas-20261223-043626).
- Vuelta atrás, build/reinicio20-usb: shasum -c 31/31 OK y check_paquete PASS (check-reinicio20.log).
