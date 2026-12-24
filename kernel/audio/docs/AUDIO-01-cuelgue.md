# Cuelgue al activar NMHDA (22-dic) y aserción de reinicio16

Sin los registros del Mac (`k1-results/pruebas/audio-hdmi-*`) la causa no está demostrada. Los dos fallos tienen en
común que AppleHDAController arranca sobre la función 1 de la GPU. Los pasos son los de `debug.nmhda_on`.

**24-dic, reinicio26: resuelto en la práctica.** Con INTx los 4 pasos pasan y se oye por el monitor. Lo de abajo
queda como registro de la investigación.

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

## Pánico del 22-dic y arreglo (INTx)
`panic(cpu 5): Local APIC error, ESR: 8 @lapic_native.c:960`, 1 s después de `debug.nmhda_on=1` (versión de un solo paso;
registros en k1-results/pruebas/audio-hdmi-20261222-032637). ESR 8 = un mensaje de interrupción que ningún APIC aceptó.
En el binario de AppleHDAController (24H241), `setupHostInterrupt` registra la fuente de interrupción del byte +8 de la
entrada de su tabla; la entrada 10de:0e0a que NMHDA reutiliza tiene 1 (MSI). NMHDA pone ahora 0 (línea INTx) en esa
entrada y no arranca el controlador si la fuente 0 no es de línea.
Demostrado: la entrada pedía MSI. No demostrado: que el MSI causara el pánico; hace falta probarlo en el Mac.

Comprobado con ioreg (solo lectura): la función de audio (HDAU) tiene la fuente 0 de línea (io-apic-1, entrada 1, flags
0x7; ningún otro dispositivo visto con ese mismo especificador) y la fuente 1 MSI (flags 0x10000). El arreglo tiene línea
que usar.

## Estado

Instalado desde reinicio19 (NMHDA 509e70af, con INTx) y el reintento de NVGFramebuffer está en el árbol. Inerte hasta
`debug.nmhda_on`; la activación por pasos (`tools/pruebas/audio.sh`, con Isaac delante) sigue sin probar.
