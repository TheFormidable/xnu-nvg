# reinicio6-pantalla (2026-12-17, arranque 18:23)
- NVGFramebuffer cargado 0.1.11, UUID DF90FB3A = sha 73e51cc4 de reinicio6-usb.
- C-047 OK: IOFBTimingRange publicado; boot-args sin nvgfbxform.
- C-163/C-170 OK: 5 modos (60, 59.94, 50, 84.9, 99.65 Hz) = las 3 DTD del EDID + estándar; en uso 1920x1080 @ 99.65 Hz (máximo del MSI MP242L; la DTD preferida del EDID es 60 Hz). Login a alta tasa sin negro.
- C-161 OK: "kernel console silenced before the first scanout", sin framebufferConsoleDisabled en ioreg; check_console_reserve.sh OK.
- C-144 OK: 692 flip_ext, 0 fallidos; sin lost/drop/busy/timeout; 1 "cursor conversion declined (1)" (aislado).
- Sin pánicos, sin Xid, sin crash de WindowServer desde el arranque (ws_gpu .diag = aviso de escrituras a disco, no crash).
- C-154: no probado (hace falta otro monitor en el mismo puerto).
