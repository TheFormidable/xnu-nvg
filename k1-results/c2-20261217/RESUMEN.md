# C2 (app de Claude en blanco) — diagnóstico 2026-12-17, sin arreglos

- DiagnosticReports: ningún .ips de "Claude Helper" ni "Claude Helper (GPU)" (diagreports-ls.txt). Crashpad del app vacío.
- Instancia principal: proceso GPU 16449 vivo desde 11:58, `--gpu-recent-crash-count=0`, NVGMetal + libnvg_vulkan + ELF 620.70.06 cargados (gpu-lsof.txt). No hay bucle de reinicio ni caída a SwiftShader.
- log show de Claude Helper desde 11:58: 243 líneas, 0 de GPU/Metal/ANGLE (solo SecError de confianza).
- No cerré la instancia principal: la sesión de Claude Code que hace el diagnóstico corre dentro de Claude.app y moriría. En su lugar lancé una 2.ª instancia con `--user-data-dir` aparte y `--enable-logging=stderr --v=0` (electron.txt, 25 s): un solo proceso GPU (24496), 2 inicios del ICD, 40/40 GPFIFO rc=0, sin "context lost", sin crash. Únicos avisos: `JIT session error: Operation not supported` (x4) y `nvg: framebuffer fetch without copies` (x2). 8 rc=-1 de SYSMEM con errno 95 (EOPNOTSUPP).
- Captura: `screencapture -x` solo saca escritorio y barra de menús; no aparece ninguna ventana (tampoco Brave). `screencapture -l <id>` de la ventana de Claude (437, onscreen, alpha 1) y de la 2.ª instancia (683) da "could not create image from window" (windows*.txt). La captura de pantalla no sirve para ver lo blanco.
- Conclusión: el GPU helper funciona; lo blanco es otra cosa (camino de presentación/composición de la superficie hacia WindowServer, o el propio WindowServer), no una caída en NVGMetal.
