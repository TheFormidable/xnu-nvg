# reinicio37 (2.ª compilación, 214a39212): sin instalar

`NVG_NMHDA_BASE=1 tools/reinicio.sh compilar reinicio37 reinicio36 40b7627e`: REINICIO PASS. La compilación anterior (f7f546f37) queda en build/reinicio37a-usb. Registros en github.com/TheFormidable/k1-results (reinicio37b-pre).

- Solo userland: los 5 kexts idénticos a reinicio36. NVGMetal d413a832, libnvg_abi d6e86727, libnvg_vulkan 554f9323.
- Sin llenado, con NVGMETAL_BUNDLE al bundle nuevo: tile, texturas y render 5/5 cada una.
- glff 4 con NVG_RUNTIME_LIB al libnvg_vulkan del bundle nuevo (DYLD_PRINT_LIBRARIES confirma libnvg_abi y libnvg_vulkan de reinicio37-usb): 50/50.
- llena.sh --segundos 300 (18:46–18:58; vmmap 120/120 del bundle nuevo): 0 datos erróneos, 0 caídas, 0 .ips nuevos, 0 Xid, WindowServer 161.
  - solas: render 28 y 28, texturas 21 y 24 (2 sin memoria cada una), tile 39 y 38.
  - juntas: render 22 bien y el resto rechazos («NVGMTLDevice refused», «FAIL pipeline triangle»), texturas 29, tile 1 y luego sin dispositivo.
