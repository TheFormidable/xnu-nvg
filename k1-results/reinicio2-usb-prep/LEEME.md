# reinicio2-usb: primer arranque K1 desde la USB con lo de reinicio2 (17-dic)

Contenido. Las rutas con → son enlaces a los builds de build/reinicio2 (HEAD 1416edee):
- nvgrm → reinicio2/b/nvgrm (XnuNvgRM, valla ISR) y nvgdisplay → reinicio2/b/nvgdisplay: van a la USB con k1_usb.sh k1.
- nvga → reinicio2/b/nvga (NVGA 0.6.43, el OUT_DIR completo con SHA256SUMS): va a la aux KC con install_auxkc.sh.
- nvgfb/NVGFramebuffer.kext (0.1.11): va a la aux KC con aux_nvgfb.sh.
- nvgmetal: el de reinicio2, firmado B2 (frontal a64864b8…). vtplugin: el de reinicio2.
- nvggl: RECOMPILADO desde HEAD, porque 1416edee cambió nvggl_nvidia.c. Incluye nvggl_publish, así que NVGGL_BOOT ya no falla.

B2 queda para un segundo arranque. k1_usb.sh reescribe las boot-args con el perfil guardado del stick, que lleva amfi_get_out_of_my_way=0x1, y config-b2.plist de la USB es de antes de este perfil.

Comando (Isaac, desde ~/xnu-nvg-work/wt-diario):
  diskutil info disk3s1 | grep -q 'Volume Read-Only: *No' && sudo "/Library/Application Support/xnu-nvg/bootguard/backup-20261217T160816Z/restore.sh" && sudo tools/tanda_final.sh instalar build/reinicio2-usb

Qué hace restore.sh, la vuelta atrás de xnvg_interno instalar:
- Quita XnuNvgRM y NVGDisplay de /Library/Extensions.
- Devuelve NVGA 0.6.40 y NVGFB a /Library/Extensions.
- Devuelve la aux KC del 15-dic.
- Vuelve a escribir las boot-args NVRAM guardadas, que son las mismas de ahora.
- Borra xnvg-starts y quita el job bootguard.
- Intenta copiar el config.plist interno; da error porque la EFI interna está montada en solo lectura, pero ese config no cambió y el script sigue.

Vuelta atrás:
- sudo tools/tanda_final.sh vuelta-atras build/reinicio2-usb
- La USB conserva la copia de config.plist junto al original (k1_usb.sh).
