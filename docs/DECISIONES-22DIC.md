# Decisiones tomadas mientras Isaac duerme (desde 22-dic 09:30Z)

Regla de Isaac: ante una decisión suya se toma la opción recomendada y queda anotada aquí.
No entra en la regla (espera a Isaac): instalar, reiniciar, activar cosas en el Mac, borrar datos o ramas,
publicar versiones o licencia, y todo lo irreversible.

## Resumen

| N.º | Hora (Z) | Decisión | ¿Reversible? |
|---|---|---|---|
| D1 | 22-dic 08:27 | No reintentar NMHDA; fuera del instalador v0.1.0 | Sí |

## Pendientes de Isaac (no se deciden solos)

Arrastrados de antes de esta noche, según las notas del proyecto:

- Licencia: no hay `LICENSE` en la raíz. Recomendado: Apache-2.0 + GPL-3.0 + NOTICE, pidiendo excepción al autor de la referencia.
- Primera versión publicada: recomendado sin binarios NVIDIA y tras probar `xnvg` en el Mac.
- Identidad del proyecto: elegir 1 de las 3 propuestas antes de aplicarla.
- Purga en GitHub Support de las capturas borradas del historial (aún visibles por SHA antiguo y en `refs/pull/285` y `286`).

## Registro

### D1 · 22-dic 08:27Z · coordinador · audio HDMI (NMHDA)

- **Pregunta:** el Mac se colgó al activar NMHDA en reinicio17. ¿Qué hacer?
- **Opciones:**
  - A (recomendada): no repetirlo; sacar NMHDA del instalador v0.1.0 y arreglarlo para reinicio18. El audio HDMI sigue sin funcionar.
  - B: reintentar en este mismo arranque. Riesgo de otro cuelgue.
- **Tomada:** A (`5db038b6`, revierte `002169da`).
- **Motivo:** no arriesgar otro cuelgue del Mac.
- **Deshacer:** `git revert 5db038b6` devuelve NMHDA al instalador. Activarlo en el Mac lo decide Isaac.
