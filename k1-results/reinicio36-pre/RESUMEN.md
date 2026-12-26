# reinicio36 (pre): release 0.1.0-rc1

- Compilado desde 40b7627e, base reinicio35 (64e60060), con NVG_NMHDA_BASE=1 (NMHDA de reinicio35, nada descargado). Sin sudo, sin GPU, sin instalar.
- REINICIO PASS: build/reinicio36-usb, 277 ficheros (faltan solo objetos y registros de compilación de nvga, que no cambia).
- Paquete 0.1.0-rc1 generado y no subido: build/paquete/xnu-nvg-0.1.0-rc1.tar.gz (36,5 MB) y .pkg (36,5 MB). PAQUETE PASS; no lleva nada de NVIDIA (100 ficheros quitados). AMFIAnchor 0.1.2 tomado de vendor-local (sha comprobado), sin descarga.
- Cambian respecto a r35: NVGFramebuffer (a0ffda2d → c6da8848), NVGMetal, libnvg_abi, libnvg_vulkan, NVGVideoDecoder, NVGGL.
- Iguales: NVGAccelerator c241f312, XnuNvgRM, NVGDisplay, NMHDA.
- build/libnvg_vkapps.dylib (77fc24e5) y build/libnvg_vkpresent.dylib (f042c797) existen.
- Volver: ~/Desktop/volver35.command.
