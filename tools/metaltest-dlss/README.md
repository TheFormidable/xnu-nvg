# Suite DLSS de MetalTest

MetalTest no está en este repositorio. Aquí va lo que se le añadió (25-dic-2026) para que no dependa de un solo disco:
`dlss.mm` (va a `src/`), `metaltest.patch` (`patch -p1` desde la raíz de MetalTest) y
`metal/frontal/NVGMetalDLSS.h` de este repositorio (se copia a `src/`). Uso: `./run.sh --dlss [--bundle NVGMetal.bundle]`.
