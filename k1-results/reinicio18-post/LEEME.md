# reinicio18 instalado: arranque del 22-dic a las 12:02:56 (USB)

## Qué está cargado
- Kexts cargados: NVGRM, NVGDisplay, NVGFB 0.1.13 y NVGA; NMHDA no está.
- En disco: NVGA 3b70d690, NVGMetal 92ad2ba3, libnvg_abi 18747250, NVGGL 35c89c0d (eabbc24d).
- boot-args: -nvkmsnosmooth ipc_control_port_options=0 -v keepsyms=1 debug=0x100 xnvg=1 xnvgcrumb=1 nvgfbbpc=10.
- 0 Xid. Informes nuevos: solo un shutdownStall del apagado de la instalación (12:02:34).
- Color a 10 bits, sin confirmar: NVGFB (f82961a9) pasa nvgfbbpc a NVKMS como colorBpc, pero no lo registra ni lo publica en ioreg. Si el enlace lo rechaza, vuelve a 8 bits sin avisar (nvgfb_core.c:937). El log solo dice «lit 1920x1080 @ 99.650 Hz».

## Tanda instalada (12:06:40-12:11:16, reinicio18-post-tanda-20261222-1206)
- Corrió 10-61 y 80, sin DPMS, CUDA ni k1_diario: 79 PASS, 2 FAIL, 10 SKIP. 0 Xid.
- F4SONDA PASS: 0 de 8 escrituras perdidas (f4sonda.log).
- FAIL M27 pretrans: es de tiempo, el fallo conocido.
- FAIL 80 «ninguno recompilado sin optimizar»: falso positivo. La única línea era la del propio `log show` (su predicado aparece en sus argumentos). Con process != "log" hay 0 líneas «compiled again without optimization» en el arranque; corregido en tools/tanda/80-mtl-compilacion.sh.
- «prepared read only»: 1262 líneas en 9 minutos, de media 140 por minuto y como máximo 207.
- nvga-copy-stats: host-refused 0x105f (4191).
- SKIP: ASPM, reset de canal, detach, VRR, rotación, DPMS, borrado de VRAM, multi-head, multi-GPU y Firefox.
