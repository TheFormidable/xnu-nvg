# Medición 2026-12-19 (tools/medicion, commit 6781f16)

Compiladas las 5 (nvg-gpu, bench_pipelines, bench_eventos, bench_vt, glbench) sin cambios. Corridas con cerrojo de GPU y alarm 300 s (`correr.sh`).
Los `.txt` son las salidas sin las líneas de traza `NVG_`; `salidas-completas.tar.gz` las tiene enteras.
Todas PASS, rc=0. WindowServer pid 159 antes y después. Sin Xid de NVIDIA (`xid.txt` solo trae ids de transacción de APFS).
