# reinicio27, tras arrancar (25-dic 00:19)

Ver checks.txt. Pantallas: con 6f6a6b7d6 el modo nativo 60 Hz (id 1) ya no está en IOFBModes; en su lugar va la copia
HDR10 0x80003000 (flags DM 0x02500007, con el bit 0x4 por omisión). CoreGraphics no la lista (solo ids 2-5 a 1080p:
99,63/84,88/59,88/50), así que MonitorPanel no tiene modo por omisión y Pantallas no carga. Sin GPU ni sudo; Ajustes lo
abrí y lo cerré yo.
