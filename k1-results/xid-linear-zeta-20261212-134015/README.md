# Arreglo del Xid 69 (color lineal), K1 12-dic, bundle build/nvgmetal-linz por inyección, sin instalar
- Antes: IOSurface + profundidad, color lineal + teselado juntos: Xid 69 y cuelgue; resolve MSAA a IOSurface: píxeles en orden equivocado.
- Después: las 10 combinaciones correctas y sin Xid (matrix-after.txt); load=LOAD conserva el contenido fuera de lo dibujado.
- MetalTest sin metalfx 41/0 (7 UNSUPPORTED); escena 154 FPS (1% low 83); ventana RenderBox sin errores.
- No ejecutada: prueba de host con lavapipe (no hay cargador Vulkan en el Mac).
- m4.sh usa io3 (swiftc -O io3.swift -o io3); io4 añade el modo load: ./io4 surf d32s8 state load.
