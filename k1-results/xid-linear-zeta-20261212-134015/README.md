# Arreglo del Xid 69 (color lineal), K1 12-dic, bundle build/nvgmetal-linz por inyección, sin instalar
- Antes: IOSurface + profundidad, color lineal + teselado juntos: Xid 69 y cuelgue; resolve MSAA a IOSurface: píxeles en orden equivocado.
- Después: las 10 combinaciones correctas y sin Xid (matrix-after.txt); load=LOAD conserva el contenido fuera de lo dibujado.
- MetalTest sin metalfx 41/0 (7 UNSUPPORTED); escena 154 FPS (1% low 83); ventana RenderBox sin errores.
- No ejecutada: prueba de host con lavapipe (no hay cargador Vulkan en el Mac).
- io4.swift se compila con swiftc -O; m4.sh usa el binario como io3.
