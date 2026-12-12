# Independencia de NullMoth por kext

Auditoría estática y build local, 2026-12-10. La rama medida es `chatgpt/independence-stage1`.

## Cómo se calcula

El porcentaje responde a una pregunta acotada: **¿puede construirse y enlazarse cada kext sin código, servicios, bundles ni rutas de build de NullMoth?** No mide estabilidad, cobertura de funciones ni compatibilidad física.

Cada kext tiene cuatro comprobaciones binarias (4/4 = 100%):

1. Sus fuentes productivas no importan headers o bibliotecas de NullMoth ni del árbol externo `nvidia-macos-driver`.
2. Su `Info.plist` no declara bundles, providers o identificadores de NullMoth.
3. Su constructor no requiere una ruta o herramienta de NullMoth.
4. La build independiente completa resuelve sus símbolos y dependencias declaradas sin NullMoth.

La suma es 20 comprobaciones para cinco kexts. Las búsquedas de nombres excluyen documentación histórica y comentarios; los nombres de NVKMS son el componente oficial de modos de pantalla de NVIDIA y no Mesa NVK.

## Resultados

| Kext | Resultado | Dependencias declaradas relevantes |
|---|---:|---|
| `XnuNvgRM.kext` (NVGRM + NVGUVM) | **100% (4/4)** | KPI de Apple; OGKM 620.70.06 se compila dentro del bundle |
| `NVGDisplay.kext` | **100% (4/4)** | XnuNvgRM, KPI de Apple y NVKMS oficial de NVIDIA |
| `NVGFramebuffer.kext` | **100% (4/4)** | IOGraphicsFamily y KPI de Apple; provider NVGDisplay del proyecto |
| `NVGAccelerator.kext` | **100% (4/4)** | IOAcceleratorFamily2, IOGraphicsFamily, IOPCIFamily, IOSurface y KPI de Apple; RM/display del proyecto |
| `NVGAControl.kext` | **100% (4/4)** | XnuNvgRM, IOPCIFamily y KPI de Apple |
| **Total** | **100% (20/20)** | Sin dependencia de ejecución o build de NullMoth detectada |

NVGAccelerator incluye dos helpers bajo `kernel/accel/fork/`. La procedencia documentada en [NVGA-A4-reuso-fork](../../kernel/accel/docs/NVGA-A4-reuso-fork.md) los atribuye a código escrito por TheFormidable/Claude, no a NullMoth; están versionados dentro de este repositorio, así que no son una dependencia externa. El resto de la búsqueda de `NullMoth` en producción encuentra comentarios de contexto, no imports ni referencias de enlace.

## Evidencia y límites

- `bash tools/build-independent.sh all`: PASS. Construyó los cinco kexts en modo compile-only. NVGRM resolvió 460 símbolos; NVGDisplay 301 símbolos de Apple y 32 de NVGRM; NVGFramebuffer declaró sus cinco bibliotecas requeridas; NVGAccelerator resolvió 1026 símbolos; NVGAControl resolvió 351. `kmutil` no cargó ni instaló ningún kext.
- `Info.plist.in` de cada bundle declara únicamente KPI de Apple y dependencias entre componentes propios de `xnu-nvg`.
- La búsqueda de imports en las fuentes productivas de `kernel/xnu`, `kernel/display`, `kernel/nvgfb`, `kernel/accel` y `kernel/uvm` no encontró rutas o bibliotecas de NullMoth ni de Mesa NVK/NAK.
- La comprobación anterior **no** demuestra que los kexts arranquen o funcionen en la GPU. No se ha hecho una prueba física con la configuración independiente; sigue pendiente preparar firmware local y una sesión K1. Esta limitación no reduce el porcentaje de independencia de dependencias.
