# K1 NVGRM 0647 (bf2eb13a) — no arrancó (2026-12-14)

- Pantalla: Isaac reporta "No se ve nada" (negro, sin texto -v).
- /Library/Logs/DiagnosticReports: sin *.panic ni Kernel*.ips hoy. Solo shutdown_stall 13:15 y 14:51, hang de firefox 15:52.
- nvram -p | grep panic: vacío (no quedó aux-panic).
- Reinicios del disco normal: 15:00, 16:18, 16:21 (reboot/shutdown 16:17/16:19 sin pánico registrado).
- No hay volumen K1 aparte montado (solo contenedor disk1: os / os - Datos).
- `log show` sin "shutdown cause" accesible sin sudo.
Conclusión: cuelgue antes de que el kernel pueda guardar pánico (o reinicio manual), no pánico registrado.
