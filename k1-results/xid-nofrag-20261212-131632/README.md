# Xid 69 de ControlCenter con el bundle nvgmetal-nofrag-fix instalado (PR 221 + d164d458), K1 12-dic 13:15
- Bundle instalado c7c9cc5978bbe51b; ControlCenter relanzado 13:15:42 (pid 17333).
- Sigue saliendo: 1 Xid 69 (mismo canal, clase ce97, offset 0x26c, dato 4) a las 13:15:44.440.
- Ya no hay pipelines rechazados (0 FailOnBinaryArchiveMiss, 0 "without a fragment function"): la causa no era esa.
- 9 drawIndexed en los 0,25 s previos; el último, primitive_image sin depth-stencil, 7 ms antes. La GPU va por detrás de la CPU: el orden no identifica el dibujo culpable.
- Los dibujos sin índices no quedan registrados.
