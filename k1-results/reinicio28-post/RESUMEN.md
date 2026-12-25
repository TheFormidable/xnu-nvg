# reinicio28, tras arrancar (25-dic 03:10)

Ver checks.txt. Pantallas sigue sin modo por omisión:
- IOFBModes vuelve a traer el id 1 (1920x1080 60,00 Hz), con DM flags 0x02100003 y DF=0x2000003: **sin el bit 0x4
  (kDisplayModeDefaultFlag)**. La copia HDR10 0xffffffff80003000 (1920x1080 60 Hz) sí lleva 0x02500007 (con 0x4).
- CoreGraphics lista los ids 1-25 (id 1 con flags 0x2100003); no lista la copia 0x80003000. Ningún modo visible para CG
  tiene el bit 0x4, y MonitorPanel (MirrorDisplays y DisplaysExt) dice "_defaultMode is nil".
- Modo actual: id 2, 1920x1080 a 99,63 Hz. Registro NVGFB: el id 1 sigue anotado "EDID-preferred native(default)".
Arreglo que falta: poner el bit 0x4 en el modo que ve CG (id 1), no solo en la copia HDR10.
