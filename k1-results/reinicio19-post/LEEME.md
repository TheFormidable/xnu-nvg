# reinicio19 instalado: arranque del 22-dic a las 16:23:07 (USB)

## Arranque
- Cargados: NMHDA, NVGRM, NVGDisplay, NVGFB 0.1.13 y NVGA. debug.nmhda_on=0.
- Lo instalado coincide con build/reinicio19-usb: NVGFB 1405ddba, NVGA 3b70d690, NVGMetal c0248c8c, libnvg_abi e1cb136c, NVGGL 11242c85.
- En la USB: XnuNvgRM 51dc227f, NVGDisplay 0e55c356, NMHDA 509e70af.
- boot-args: -nvkmsnosmooth ipc_control_port_options=0 -v keepsyms=1 debug=0x100 xnvg=1 xnvgcrumb=1 nvgfbbpc=10.
- 0 Xid y sin pánicos. Único informe nuevo: un shutdownStall del apagado de la instalación (16:21:52).
- NVGFB a las 16:23:11:
  - dpy 0 HDMI connected, EDID de 256 B, 25 modos.
  - audio: connector 1 HDMI connected 1 (ok).
  - lit 1920x1080 @ 99.650 Hz.
  - color: asked and accepted bpc 10 format 0 vibrance 0.
  - Sin hotplug desde el arranque.

## Tanda instalada (reinicio19-post-tanda-20261222-1626, NVG_TANDA_NO_DPMS=1, sin CUDA ni k1_diario)
82 PASS, 0 FAIL, 10 SKIP, 0 Xid. Pasan también 47 (PARALLEL_DS PASS) y M27 (PRETRANS PASS).

| Script | Inicio | Duración |
|---|---|---|
| 10-rmp | 16:26:15 | 20 s |
| 20-fbr | 16:26:35 | 9 s |
| 30-acc | 16:26:44 | 11 s |
| 35-acc-perf | 16:26:55 | 5 s |
| 36-acc-import | 16:27:00 | 7 s |
| 37-acc-pitch | 16:27:07 | 2 s |
| 38-acc-captura | 16:27:09 | 10 s |
| 39-acc-f4 | 16:27:19 | 10 s |
| 40-air | 16:27:29 | 13 s |
| 45-mtl-ws | 16:26:44 | ~3 min, en paralelo con las demás (no alarga la tanda) |
| 46-mtl-rechazos | 16:27:42 | 16 s |
| 47-mtl-parallel-ds | 16:27:58 | 3 s |
| 50-mtl-sondas | 16:28:01 | **99 s** |
| 60-gl | 16:29:40 | 3 s |
| 61-gl-respaldo | 16:29:43 | **59 s** |
| 80-mtl-compilacion | 16:30:42 | 5 s |
| Total | | 4 min 32 s |

En 50-mtl-sondas cada sonda se compila con clang (~1 s) y corre en 2-4 s. Las lentas:
- pretrans: 15 s.
- Vídeo (bgra y vtref, RELOADED e iuno): 33 s en total, de 16:29:07 a 16:29:40, sobre todo iuno (bgra 17 s, vtref sw+hw 10 s).
- En 61-gl-respaldo, gl_bench corre 6 configuraciones x 2 veces (12 procesos) a 300 cuadros cada una: unos 5 s por proceso.
