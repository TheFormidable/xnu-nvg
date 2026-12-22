# Cuelgue al activar NMHDA (22-dic) y aserción de reinicio16

Sin los registros del Mac (`k1-results/pruebas/audio-hdmi-*`) la causa no está demostrada. Los dos fallos tienen en
común que AppleHDAController arranca sobre la función 1 de la GPU. Los pasos son los de `debug.nmhda_on`.

## Descartado por el código
- **NVGFramebuffer**: dejó de buscar NMHDA a los 12 s de arrancar; no participó en la activación tardía.
- **Activar tarde o desde el sysctl**: solo hace `registerService` asíncrono; el enganche es el mismo que en el
  arranque de la referencia, y en reinicio16 (en el arranque) también falló.
- **AppleALC añade nuestro 10de:22ec**: no; solo parchea IDs de GK107 a GP104. Sí renombra la función a HDAU y pone
  `hda-gfx`/`connector-type`.
- **Volumen** (`nmhdavol=1`): no estaba pedido.

## Hipótesis, de más a menos probable, y prueba que la distingue
1. **DMA sin coherencia**: Linux activa el snoop (config 0x4c/0x4d/0x4e) en todo audio NVIDIA; NMHDA no lo hacía.
   Ahora se activa antes del arranque del controlador. Prueba: `snoop=` en la nota del paso 2 con los bits a 0 y, con
   el arreglo, sin aserción ni cuelgue.
2. **Interrupción**: Linux usa INTx, no MSI, en audio NVIDIA. Una línea sin atender cuelga todo. Prueba: cuelgue con
   la nota en `2 start: antes` aun con snoop. Arreglo posible: forzar INTx.
3. **Enumeración del códec** tras anunciar el enlace. Prueba: paso 2 limpio y cuelgue en `3 anuncio`.
4. **Función apagada o sin decodificar** (`pm` en D3, `cmd` sin bit 1, `bar0` a cero). Se lee en la misma nota.
5. **Verbos de topología**. Prueba: pasos 1 a 3 limpios y fallo en `4 topologia`.

La referencia no hace nada de 1, 2 ni 4 (`nv_audio_dynamic_power` es un stub en su NVRM).
