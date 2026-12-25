# B1/B4: arrancar desde el disco interno, con guardia de arranque

> **25-dic-2026:** el arranque desde el disco interno está verificado por Isaac; queda otro disco sin driver ni boot-args solo para rescate. Lo de abajo es el plan de preparación.

Isaac 16-dic (tarjeta): prepararlo todo e instalar en el disco interno solo con su OK.

## Piezas

- **Guardia en el núcleo:** `kernel/xnu/kpi/nvxnu_service.cpp`, `k1_guard_refusal`.
  - Con `xnvgguard=1`, cada arranque suma uno a NVRAM `xnvg-starts`, con escritura inmediata.
  - Cuando lee 2, XnuNvgRM se queda inerte y el Mac arranca con el framebuffer del firmware.
  - `-xnvgoff` lo apaga durante un arranque.
  - Si la puerta abre, publica el recurso `xnvg-guard-on`.
  - Sin `xnvgguard=1` no cambia nada. El USB K1 sigue igual.
- **NVGAccelerator y NVGFramebuffer** reciben `IOResourceMatch xnvg-guard-on` en la copia que instala el instalador. Si la puerta está cerrada, todo queda inerte. NVGDisplay y NVGAControl ya cuelgan de XnuNvgRM.
- **Trabajo de launchd** (`tools/install/xnvg-bootguard.sh`). La prueba es `tools/install/test_bootguard.sh`, con 9 comprobaciones.
  - Si WindowServer aguanta 45 s sin informes nuevos, el arranque es bueno y borra el contador.
  - Si WindowServer entra en bucle con NVGFramebuffer, pone el contador a 2 y reinicia una vez.
  - Si la puerta se cerró y hay copia previa, ejecuta `restore.sh` y reinicia.
- **Instalador** (`tools/install/xnvg_interno.sh`).
  - `plan` no cambia nada: busca el OpenCore interno, muestra los boot-args de antes y de después, deja `config-xnvg.plist` y monta la colección de prueba si se ejecuta con sudo.
  - `instalar --confirmo-disco-interno` sigue este orden:
    1. Hace la copia y su `restore.sh`.
    2. Monta la colección de prueba.
    3. Copia los kexts a /Library/Extensions y monta la auxKC.
    4. Instala el trabajo de la guardia.
    5. Por último, añade `xnvg=1 xnvgguard=1` a los boot-args del config.plist interno.
  - `vuelta-atras` y `estado`.

## Estado

| # | Qué | Estado |
|---|---|---|
| I1 | Guardia en el núcleo y recurso | escrito, compilar en el Mac |
| I2 | Trabajo de la guardia | hecho, prueba en la nube 9/9 |
| I3 | Instalador con plan, instalar, vuelta atrás y estado | escrito |
| I4 | `plan` en el Mac (OpenCore interno, colección de prueba) | **PASS 17-dic** (0427809): OpenCore interno en disk1s1, repositorio de prueba en /var/tmp de root, boot-args sin los del driver de referencia |
| I5 | Instalar, con el OK de Isaac, y reiniciar sin USB | espera a Isaac. Orden (17-dic): primero arrancar bien desde el USB K1 (las extensiones de sistema nuevas solo se habilitan desde ahí) y después instalar en el interno. Isaac 17-dic 18:25Z: no pasar al disco interno por ahora; seguir mejorando el driver desde el USB |
