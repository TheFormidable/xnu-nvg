# reinicio17 instalado (final56, HEAD b54c34d7): arranque del 22-dic a las 02:44:28

## Qué está cargado
- En la EFI de la USB: XnuNvgRM 51dc227f, NVGDisplay 0e55c356 y NMHDA 2146870b.
- En el disco: NVGA 8a1708ea, NVGFB f82961a9, NVGMetal bcf431c6, libnvg_abi 0919d43f, NVGGL 22850c25 y NVGVideo 31e63c5f.
- boot-args sin amfi ni nvgfb*: HiDPI, HDR y color quedan apagados.
- `debug.nmhda`: «probe HDAU held until debug.nmhda_on=1», es decir, sin enganchar.

## Revisión del arranque
- 0 Xid, 0 AMFI deny, 0 «RM_MAP_MEMORY_DMA refused», 0 BIG_PAGE malos y 0 busy timeout.
- Informes nuevos: dos shutdownStall del apagado anterior (02:43 y 02:44, el de la instalación) y un swift-frontend ajeno.
- WindowServer a los 15 min: 7,5 % de CPU y 565 MB de RSS.
- Terminal (02:48-02:56): 17 «write hold refused», todos de Terminal pid 393; el contador nvga-holds-refused-compositor marca 13. Es la regla F4 de nvga_core.c, igual que en reinicio16c (que ya tuvo 4). El arreglo 099179263 no está en este paquete. Log del minuto 02:53: terminal-0253.log.
- Ruido: «IOMemoryDescriptor … prepared read only» con backtrace, hasta unas 2600 veces por minuto (también en reinicio16c). Viene de sys_host_pages → host_map → nvga_ce_copy_rows → a4_copy_rows → nvga_cpu_unlock: el prepare(kIODirectionInOut) de nvga_surf.cpp:183 sobre un descriptor de solo lectura.

## Tanda en GPU contra lo instalado (02:59-03:08, reinicio17-post-tanda-20261222-0259)
- Primero: iosurf2m 0 de 64 malas; nvgmetal_tile PASS; winograd 15/15 (con la conv de MPSGraph); accout PASS.
- Tanda: 78 PASS, 1 FAIL, 11 SKIP. 0 Xid y 0 refused.
- FAIL M27 pretrans, de tiempo: la compilación en segundo plano fue 1,41 veces más rápida y la prueba pide 1,5 (601 frente a 427 ms; carga media 3,5 a los 25 min del arranque). Sobre el mismo bundle sin instalar pasó (1,77 veces).
- SKIP: ASPM, reset de canal (0 Xid, no se provoca), detach/apagado, VRR, rotación, DPMS, borrado de VRAM, multi-head, multi-GPU, Firefox y CUDA. Quedan como «no validado físicamente».
