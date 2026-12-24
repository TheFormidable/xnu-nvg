# K1: instalar, arrancar, probar y volver atrás (24-dic-2026)

**K1** quiere decir arrancar desde un USB OpenCore separado: F12 → USB. Su EFI se monta como `/Volumes/EFI` (disk3s1). El disco interno y su EFI no se tocan, y para recuperar basta con arrancar sin el USB. Mientras Isaac no diga otra cosa, todo se hace desde el USB. El disco interno (B1/B4) está preparado en [B1-B4-INTERNO.md](B1-B4-INTERNO.md).

Normas:
- Reiniciar siempre desde el menú Apple, porque los apagados forzados dañan APFS.
- Todo lo que pide reiniciar va en un único reinicio.
- Isaac pega los comandos con `sudo`; la RC no tiene sudo.
- Las pruebas en la GPU usan el cerrojo `~/xnu-nvg-work/.gpu-lock`: `mkdir` antes, escribir hilo y prueba en `owner`, y `rm -rf` al acabar. Nunca dos pruebas a la vez.

**Arranque actual: reinicio26** (24-dic, `k1-results/reinicio26-post/`): NVIDIA 620.85.02, HDR y 10 bits, HiDPI apagado, `revcpu=0`. Tanda 82/1/12, 0 Xid; audio HDMI probado por pasos. Los arranques se compilan e instalan con `tools/reinicio.sh`. Antes de instalar, `sudo kernel/k1/install_firmware.sh 620.85.02`, porque `tanda_final.sh instalar` no copia el firmware. Vuelta atrás a 620.70.06: el LEEME. Antes de cada reinicio, `tools/check_paquete.sh`.

Para que pase la prueba de captura (A4), Terminal necesita permiso de Grabación de pantalla, que se da en Ajustes del Sistema → Privacidad y seguridad.

## 1. Preparar un arranque (en el Mac, sin sudo)

Cada arranque tiene su carpeta `build/reinicioN-usb` en `~/xnu-nvg-work/wt-diario` y su `k1-results/reinicioN-prep/LEEME.md`. El LEEME lleva:
- qué contiene y el sha256 de cada pieza;
- los boot-args;
- el comando único;
- las pruebas tras el arranque;
- la vuelta atrás.

Compilar: README, sección 3. Firmar con B2: [B2-AMFI.md](B2-AMFI.md).

## 2. Instalar (Isaac, un comando)

Hoy se usa `tools/reinicio.sh instalar <N> <VUELTA>` (compila antes con `tools/reinicio.sh compilar <N> <BASE> <COMMIT>`; ver su cabecera). Por debajo hace esto:

```bash
cd ~/xnu-nvg-work/wt-diario && diskutil info disk3s1 | grep -q 'Volume Read-Only: *No' && sudo tools/tanda_final.sh instalar build/reinicioN-usb && sudo tools/install/b2_usb.sh /Volumes/EFI && sudo tools/vulkan-apps.sh --install
```

- `tanda_final.sh instalar` hace tres cosas:
  - mete NVGA y NVGFB en la auxKC;
  - instala NVGMetal, NVGGL y NVGVideoDecoder;
  - escribe XnuNvgRM y NVGDisplay en el USB con el perfil K1 (`kernel/k1/k1_usb.sh k1`).
- Cada vuelta atrás queda en `build/reinicioN-usb/vuelta-atras.txt`.
- Si la carpeta no trae kexts (`build/finalNN`), no hay que reiniciar: basta con volver a abrir las apps.
- `b2_usb.sh` deja AMFI encendido (AMFIAnchor) y guarda `config.plist.antes-b2`.
- `vulkan-apps.sh --install` pone el Vulkan propietario para las apps de terceros.
- Si el `grep` falla, la EFI está en solo lectura: `sudo diskutil unmount disk3s1 && sudo diskutil mount disk3s1` y repetir.

Luego se reinicia desde el menú Apple y se elige el USB con F12.

Boot-args: `-nvkmsnosmooth ipc_control_port_options=0 -v keepsyms=1 debug=0x100 xnvg=1 xnvgcrumb=1`. Los interruptores están en el README, sección 4.

Variables de NVGMetal para todos los procesos, sin sudo: una línea `NOMBRE=valor` en `/Users/Shared/xnu-nvg/env.txt`, que se aplica tras cerrar sesión o reiniciar. Por ejemplo, `NVG_RECOVER=1` activa la recuperación tras Xid en WindowServer.

## 3. Probar tras el arranque

```bash
cd ~/xnu-nvg-work/wt-diario && tools/tanda_final.sh pruebas </dev/null
```

- `pruebas` lanza `tools/k1_diario.sh` y los guiones `tools/tanda/NN-*.sh`. Cada uno escribe una línea `CHECK PASS|FAIL|SKIP` en `k1-results/tanda-<fecha>/checks.txt`.
- `tools/tanda/70-cuda.sh DIR api,dylib,vk,optix,managed` prueba CUDA ([CUDA-UVM.md](CUDA-UVM.md)).
- `tools/tanda_final.sh apps` prueba los píxeles de apps reales ([tools/pixeles/README.md](../tools/pixeles/README.md)).
- Estado: `ioreg -rxw0 -c XnuNvgRM | grep xnvg-`, `tools/vulkan-apps.sh --status` y `tools/nvg-smi`.
- Si algo falla, justo después y antes de reiniciar: `tools/k1_collect.sh 45`. Recoge kexts, ioreg, contadores del log (Xid, rechazos, `stalling for detach`) e informes de caída.
- Si la pantalla se queda negra pero el Mac responde, las pruebas siguen: hay que reunir toda la información posible.

## 4. Volver atrás

- Todo: `sudo tools/tanda_final.sh vuelta-atras build/reinicioN-usb` y reiniciar.
- Solo B2: `sudo cp /Volumes/EFI/EFI/OC/config.plist.antes-b2 /Volumes/EFI/EFI/OC/config.plist`.
- Vulkan para apps: `sudo tools/vulkan-apps.sh --remove`.
- Si no arranca: F12 y elegir el disco interno, que arranca como siempre. Desde allí se aplican las líneas de arriba.

## Lo que un K1 aún no prueba

- Multi-monitor o multi-GPU.
- DSR y surround.
- HDR visto en el monitor (se enciende, pero sin validar).
- VRR (el monitor no lo tiene).
- Audio HDMI real.
- Metal 4 (solo existe en macOS 26).

La guía anterior, con las fases A–D del 15-dic, está en [historico/K1-PLAN-15DIC.md](historico/K1-PLAN-15DIC.md).
