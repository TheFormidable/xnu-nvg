# reinicio35 (pre)

- Compilado desde 64e60060 (incluye 23a2a881 «30 fps junto al Dock», 1075fb19 y 2ca30d6a), base reinicio34 (539c2c28). Sin sudo, sin GPU, sin instalar.
- REINICIO PASS: build/reinicio35-usb, 322 ficheros, todo NVIDIA 620.85.02, KEXT_UNDEF PASS en los 5 kexts.
- Cambian respecto a r34: NVGAccelerator (381a4fd0 → c241f312), NVGMetal, libnvg_abi, libnvg_vulkan, NVGVideoDecoder, NVGGL (y las copias .nvgx firmadas).
- Iguales: NVGFramebuffer, XnuNvgRM, NVGDisplay, NMHDA.
- Instalar: tools/reinicio.sh instalar reinicio35 reinicio34. Volver: ~/Desktop/volver34.command.
