# build/reinicio: preparación de la pasada con reinicio (17-dic)

Todavía no se ha instalado nada. Ahora mismo está instalado final6, no final7: /Library/GPUBundles/NVGMetal.bundle tiene el frontal f42af748….

## nvgrm/XnuNvgRM.kext (para DIR/nvgrm en tools/tanda_final.sh: USB con k1_usb.sh k1)
- Compilado con kernel/k1/build_kext.sh vendor-local/ogkm620, sin --uvm, igual que nvgrm-0648. Repo 230b4104.
- Reutilicé el k0c de build/nvgrm-0648; kernel/k0c no ha cambiado desde ccae26da.
- Incluye 8da6b47, la valla ISR: los símbolos _nvxnu_kpi_irq_kick e irq_kick_action están en nm-m.txt.
- K1 BUILD PASS: 472 símbolos resueltos y 0 sin resolver, 0 FPU, diagnostics OK, 32/32 exports de NVGDisplay. Detalle en nvgrm/k1-build.txt.
- sha256 del ejecutable: 869c882567970fdb4dfd21608c8fd94c4bbef0a7b137f21e71faad2eaad66594

## nvgmetal/NVGMetal.bundle (para DIR/nvgmetal)
- Copia de build/final7 (frontal 6887643421612dd3…), firmada con B2:
  nvgmetal_elfsign.sh, identidad 02ae432783b2019242efbdee5d0f8487dbbe16ac, keychain ~/xnu-nvg-signing/signing.keychain-db.
  Resultado: NVGMETAL_ELFSIGN PASS, 55 twins .nvgx. No pidió contraseña ni ninguna interacción.
- NVGMETAL_CHECK PASS (2396 MiB, contando las twins). Al volver a firmar cambia el hash del frontal:
- sha256 NVGMetal: be4454d1a0421282d084a08f61c9ff53c5bc27be8c81f3228dc7b3dad6d89b96
- sha256 NVGVideoDecoder: 28110eb6dead5141b6d40a47618b5da8c322a6cb096f3cbcd88cbd18a204ecac
