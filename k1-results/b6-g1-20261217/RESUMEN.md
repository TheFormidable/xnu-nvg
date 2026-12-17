# K1 17-dic (reinicio2-usb): B6 + B5 G1
1 Estado: 15.8.3 24H241; NVGRM/NVGDisplay/NVGFramebuffer 0.1.11/NVGAccelerator 0.6.43 cargados; 0 Xid desde arranque, sin panic nuevo. PASS
2 B6: loginwindow (pid 164, root) abre NVGMetal (RTX 5050, 8151 MiB, layouts medidos; DLSS no por cuenta de sistema). WindowServer (159) con el driver. nvgmetal_compute sin sudo: PASS 53/53. Prueba root no-Apple con sudo: PENDIENTE (sudo pide contraseña).
3 B5 G1: recover_probe --fault (una vez): 0 failed: PASS, rc=0, ~6 s. Un Xid solo en recover_probe: Xid 109 CTX SWITCH TIMEOUT (no 31/MMU). Dispositivo reconstruido, mismas direcciones GPU (0xe000000000/0xe000100000), CPU rebind a la dirección vieja, bytes 0x1234abcd conservados. WindowServer mismo PID 159; pantalla responde; nvgmetal_compute después PASS 53/53.
Notas: WindowServer escribe "initStandinWithDevice: importing 4096 bytes" cada ~10 ms (ruido de log). Sandbox de com.apple.WebKit.GPU niega file-map-executable de NVGMetal (Safari GPU sin driver).
