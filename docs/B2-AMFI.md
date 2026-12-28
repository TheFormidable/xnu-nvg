# B2: AMFI encendido

Objetivo: arrancar sin `amfi_get_out_of_my_way=0x1` (ni `amfi=0x80`) y que WindowServer y las apps con hardened
runtime carguen NVGMetal y el cierre ELF de NVIDIA.

## Qué bloqueaba (resuelto desde reinicio3)

1. **El bundle NVGMetal (Mach-O)** en un proceso de plataforma (WindowServer). La validación de bibliotecas de AMFI
   solo deja mapear código de Apple ("mapping process is a platform binary, but mapped file is not").
2. **El cierre ELF de NVIDIA.** `nvg_loader.c` copia cada ELF en memoria anónima y la pasa a `PROT_EXEC` con
   `mprotect`. Con AMFI activo, en un proceso con hardened runtime o de plataforma, una página anónima ejecutable sin
   firma se rechaza o mata el proceso (CS_KILL). Este es el problema propio de xnu-nvg. El driver de referencia no lo
   tiene, porque sus bibliotecas ya son Mach-O.
3. **El RWX anónimo que pide el ICD** (0x2000 prot=7, fila X1). Ya se contesta ENOMEM y el ICD sigue sin él
   (0dd2f1c). Con AMFI activo se queda igual.

## Cómo lo resuelven otros (solo guía)

- **Rama antigua del fork de Isaac (3.0.20, reutilizable):** `tools/make_amfi_anchor.sh` crea una CA propia con el marcador de
  plataforma (1.2.840.113635.100.6.22) y el kext ancla de AMFIAnchor (b00t0x). Firma el bundle con esa CA, y AMFI la
  trata como de plataforma. Se probó en 26.7.3. AMFIAnchor cubre Darwin 20 a 25, es decir 15.8.3 incluido, y pide
  Lilu 1.7.2 o posterior.
- **Driver de referencia vigente (3.3+):** el kext NMTrust envuelve `mac_file_check_library_validation` y
  `mac_file_check_mmap`. Solo deja pasar los cdhash de su lista, y solo dentro de su carpeta.

## Diseño

- **Punto 1:** AMFIAnchor con la CA de Isaac, que ya existe en su fork. El bundle se firma con la hoja de esa CA, no
  ad hoc.
- **Punto 2:** un gemelo Mach-O firmado por cada ELF (`metal/install/nvgmetal_elfsign.sh`).
  - Cada `<lib>.so.620.70.06` tiene su `<lib>.so.620.70.06.nvgx`. Es un dylib x86_64 cuya sección `__TEXT,__nvg_elf`
    contiene el ELF byte a byte. Se hace con `clang -dynamiclib` y `.incbin`, con alineación de 16 KiB.
  - El gemelo se firma con `codesign` y la misma identidad. El ELF de NVIDIA no se modifica.
  - `nvg_loader.c` (`wrapper_open`) hace lo siguiente:
    1. Abre el gemelo, comprueba el SHA-256 del manifiesto sobre la sección y registra la firma con
       `fcntl(F_ADDFILESIGS_RETURN)`, como hace dyld.
    2. Tras relocalizar, `protect_module` mapea cada rango `r-x` con `MAP_FIXED` desde el fichero.
    3. Esto solo ocurre si los bytes relocalizados de ese rango son los del fichero (ninguna relocalización tocó
       código; TEXTREL ya se rechaza) y si el segmento no tiene bss.
    4. El núcleo comprueba cada página contra la firma.
  - Sin gemelo, o si el gemelo no sirve, el comportamiento es el de antes: se anota el motivo y se usa el ELF.
  - `NVG_ELF_SIGNED=0` desactiva el gemelo.
- **Procesos root (B6, X9):** van aparte.

## Etapas

| # | Qué | Estado |
|---|---|---|
| A1 | Cargador: gemelo firmado y código mapeado desde el fichero | hecho (0b469d9, 44d0eba) |
| A2 | `nvgmetal_elfsign.sh`: gemelos y nueva firma del bundle | hecho (55 gemelos, 2,3 GB el bundle) |
| A3 | Mac, AMFI apagado (sin reinicio): bundle con gemelos ad hoc → sondas compute/render PASS y log "N executable ranges from the signed wrapper" | **PASS 16-dic**: compute 44/44, render 277/278 (solo rog, S6/M42 de siempre), 5 módulos con su código desde el gemelo, vmmap sin r-x anónimas, 0 Xid |
| A4 | Mac: CA nueva de Isaac (`tools/make_amfi_anchor.sh`, claves en ~/xnu-nvg-signing y llavero propio) y firma de bundle y gemelos con ella (`nvgmetal_elfsign.sh BUNDLE LEAF_FP LLAVERO`); `codesign -dv` muestra la cadena; EFI/OC/config-b2.plist preparado (Lilu → AMFIAnchor → ancla, sin AMFIPass ni amfi_get_out_of_my_way) | **hecho 16-dic** (0c7ee1cf, 1293c068): 55 gemelos firmados, cadena hoja → Code Signing CA → Root CA en bundle y gemelos, compute 44/44 con el bundle firmado; ancla `org.theformidable.xnu-nvg.AnchorInjector` y AMFIAnchor 0.1.2 en EFI/OC/Kexts; config-b2.plist pasa plutil (config.plist.antes-b2 = vuelta atrás) |
| A5 | **PASS 17-dic (reinicio3-usb, `k1-results/reinicio3-post`: sin amfi en boot-args, AMFI deny 0; sigue en reinicio4–7)**. Reinicio con AMFIAnchor y sin `amfi_get_out_of_my_way`: WindowServer con NVGMetal, 0 rechazos AMFI en `log show --predicate 'sender == "AppleMobileFileIntegrity"'` | preparado 17-dic para el segundo arranque desde el USB (`k1-results/reinicio3-prep/LEEME.md`): `sudo tools/tanda_final.sh instalar build/reinicio3-usb && sudo tools/install/b2_usb.sh /Volumes/EFI`. NVGGL, NVGGL.loader, libnvggl_nv, nvggl_publish, libnvg_vulkan y VT firmados con `tools/install/b2_sign_extra.sh`. Vuelta atrás = config.plist.antes-b2 |
