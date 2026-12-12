# Bisección del Xid 69: killall ControlCenter x12 (con permiso), bundle instalado 12:46
- 12 de 12 reinicios dan exactamente 1 Xid 69: base 3/3, NVG_TESSELLATION=0 3/3, NVG_TEXEL_BUFFER=0 3/3, NVG_DONE_SPIN_US=0 3/3.
- Variables puestas con launchctl setenv (dominio gui, comprobado con launchctl print); ps eww no muestra el entorno de procesos de Apple. Quitadas al final.
- Cada vez: 4 pipelines de RenderBox fallan por FailOnBinaryArchiveMiss, 9 drawIndexed, IOSurface 256x256 importada, último draw con 1 instancia; después del Xid ControlCenter no registra más dibujos en 12 s.
