# Xid de la GPU (log del sistema, leído el 12-dic ~05:10; sin provocar nada)
- 32 Xid desde el 11-dic 03:24 (el NVRM más antiguo del log) hasta el 12-dic 04:53:37; 1 en el arranque actual. Nada en /var/log ni DiagnosticReports.
- Todos Xid 69, Class Error, Class 0000ce97, Offset 0000026c, Data 00000004, ErrorCode 00000080: 31 ControlCenter, 1 NotificationCenter. El ChId varía.
- En todos, el mismo proceso hace drawIndexed (prim 4, 4 índices de tipo 0, instancias variables) a ±2 s; en 26 hay además "precondition failure" de RenderBox.
- Arranque actual, justo antes: path_exterior_vertex + path_exterior_fragment, "the driver refused the fresh keys" (vk 1000297000).
