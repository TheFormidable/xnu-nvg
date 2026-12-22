# Documentación histórica

22-dic: se archivan `RECHAZOS.md`, `PARIDAD-PORCENTAJE.md` y `AIR2NVVM-PORCENTAJE.md` (superados por la auditoría).

Registros de etapas y planes **superados**. Se conservan por la evidencia que citan (validaciones físicas, decisiones) pero **no describen el estado actual ni el procedimiento vigente**: para eso, el [README](../../README.md) y [docs/INDICE.md](../INDICE.md).

- `Stage N` (RM-*, WORKER-*, ELF-*, GUEST-*, FD-*, PTHREAD-*, *-ABI, NATIVE-BIND, LINK-ABI…): laboratorio del runtime ELF/glibc y de las sondas del RM (stages 0.1–144), cuando el objetivo era sustituir NVK/NAK en el fork de la referencia. El resumen está en `HISTORIAL-STAGES.md`.
- `ESTADO-MAIN.md` y `PLAN-ESCRITORIO.md` (5-dic): qué entró a `main` en las tres primeras integraciones y el plan cuando el monitor aún salía en blanco. Superados por [K1-PLAN.md](../K1-PLAN.md) y [PENDIENTES.md](../PENDIENTES.md).
- `INDEPENDENCIA-ETAPAS.md`, `INDEPENDENCIA-KEXT.md`, `PRODUCTION-ROADMAP.md`, `REF-PRODUCTION.md`: etapas de independencia de la referencia y contratos de producción del 8–10-dic (rama `chatgpt/independence-stage1`, ya integrada y borrada).
- `K1-30…K1-37-*.md`: notas de la integración de ChatGPT (10-dic), ya dentro de `claude/nvga-24H241`.
- `ESTADO-13-15DIC.md`: las secciones «Estado» del README del 13-dic a la mañana del 17-dic (K1 diario, Angry Birds, tanda del 15-dic, reinicio2-usb).
- 19-dic (revisión completa de la documentación): `K1-PLAN-15DIC.md` (fases A–D y versiones instaladas del 15-dic), `TANDA-SIGUIENTE.md` y `TANDA-FUNCIONAL.md` (tandas del 14 y 15-dic), `AUDITORIA-VISUAL.md` (fallos visuales del 14-dic, resueltos), `PENDIENTES.md` (inventario del 14-dic; lo que sigue sin hacer está en `../AUDITORIA-REFERENCIA.md`), `PARIDAD-REFERENCIA.md` (matriz del 11 al 13-dic), `RAMAS-INTEGRADAS.md` y `STAGE-144.md`.
