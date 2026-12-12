# Xid 69 reproducido en un programa propio (io2.swift), K1 12-dic, bundle instalado nvgmetal-skip
- Color en un IOSurface 256x256 BGRA (lineal) + adjunto de profundidad (D32 o D32S8), con o sin estado: Xid 69 (ce97 0x26c dato 4, código 0x9c) y el command buffer no termina nunca (status 3).
- El mismo IOSurface sin profundidad: correcto. Textura normal con profundidad: correcto.
- Ejecución: swiftc -O io2.swift -o io2; bash m.sh
