# reinicio20: preparación (22-dic, arranque del disco interno tras el cuelgue HDMI)

Compilado desde 74b6c057 con tools/reinicio20.sh: **REINICIO20 PASS**. No se instaló nada ni se tocó la GPU.

## Paquete build/reinicio20-usb (sha256, 8 primeros)
- Nuevos: NVGAccelerator 3c97374f, NVGFramebuffer 26308630, NVGMetal 9022bb2e, libnvg_abi 24ab686a, NVGVideoDecoder (del bundle) 0fb06ecb, NVGGL cdd72418.
- Reutilizados de reinicio19: XnuNvgRM 51dc227f, NVGDisplay 0e55c356 (enlaces a build/reinicio16-usb y build/reinicio17-usb: no borrar esas carpetas), NMHDA 509e70af.
- check_paquete: PAQUETE PASS (símbolos de los 5 kexts, +x, todo 620.85.02, Lilu 1.7.3 de la USB). Firma B2.

## Pruebas host (sin GPU)
- kernel/accel/host/run_host.sh: PASS (host-nvga.log).
- kernel/nvgfb/host/run_host_tests.sh con vendor-local/ogkm-620.85.02: PASS (host-nvgfb.log).

## ¿Vale reinicio20_instalar.sh (y "vuelta") desde este arranque? Sí, solo comprobado leyendo
- Arranque: disco interno (disk1s4s1 «os»), 17:51:19 hora local. boot-args con amfi_get_out_of_my_way=0x1 y amfi=0x80. SIP personalizado: firma de kexts y protección de ficheros apagadas.
- Cargados: NVGFramebuffer 0.1.13 (sha 1405ddba, el de reinicio19) y NVGAccelerator. No está cargado XnuNvgRM, porque viene de la USB.
- USB: disk3s1, etiqueta EFI. El awk del guion la encuentra. config.plist pasa plutil y se puede escribir. k1_usb.sh status: boot-args xnvg=1 nvgfbbpc=10; NVGRM y NVGDisplay activos.
- install_auxkc, aux_nvgfb, nvgmetal_install (install), nvggl_install, b2_usb, vulkan-apps y k1_usb: bash -n OK, y ninguno necesita la GPU ni un kext cargado en install. Solo ws/status leen ioreg, y sin NVGA dan INFO, no fallo.
- bash -n reinicio20_instalar.sh: OK. La línea kern.boottime da 1797979879. No hay cerrojo viejo.
- build/reinicio19-usb está completo (nvgrm, nvga, nvgfb, nmhda, nvgdisplay, nvgmetal, nvggl) y su SHA256SUMS da 0 diferencias.
- No hizo falta cambiar ningún guion.
