# NVGGL: NVIDIA's OpenGL for apps

GLEngine loads the renderer bundle named by the accelerator's `IOGLBundleName`. With NVGGL armed, `NVGGL.bundle`
(Apple's 134 symbols, forwarded by `gen_forward.py`'s stubs) dlopens `libnvggl_nv.dylib` (`nvggl_nvidia.c`), which puts
NVIDIA's GL into the CGL context's dispatch table. System processes (/System/Library, /usr, /bin, /sbin, /Library/Apple)
keep Apple's GL; `NVGGL.apps` only holds overrides (`-NAME`, `NAME [present] [DYLIB]`, `*off`). Framebuffer 0 is an NVIDIA
FBO of the drawable's size; presenting goes through an IOSurface, with a CPU copy when that is refused.

Install: `sudo gl/gld/nvggl/nvggl_install.sh install` (also done by the package installer and `tools/tanda_final.sh
instalar`). Host test (Linux, CI): `sh gl/gld/nvggl/test_nvggl.sh`.

On the Mac (K1, NVGA >= 0.6.31 with Metal armed), one command; it always puts Apple's OpenGL back at the end:

```
gl/gld/nvggl/k1_nvggl.sh
```

Results in `~/xnu-nvg-work/nvggl-k1-<time>/resumen.txt`.

Dev rounds without root: `gl/gld/nvggl/dev_setup.sh` once per boot (sudo: installs, names gld_spy_probe with this
checkout's `build/libnvggl_nv.dylib`, publishes nvgl), then `gl/gld/nvggl/round_nvggl.sh` (rebuild + probe + log) as
often as needed. Results in `~/xnu-nvg-work/nvggl-r-<time>/resumen.txt`. `nvggl_publish apple|nvgl` sets NVGA's `nvga-gl` without
building nvga_ctl.

Undo by hand: `sudo gl/gld/nvggl/build/nvggl_publish apple` (and `sudo gl/gld/nvggl/nvggl_install.sh uninstall`).

`build/extra_probe build/libnvggl_nv.dylib` checks, without installing, the entry points macOS does not export
(`nvggl_extra.h`; `NVGGL_EXTRA=0` turns them off).

## Vsync en pantallas de más de 60 Hz

**Encendido por defecto** (`NVGGL_VSYNC=0` lo apaga). Cada cuadro pasa `NVGGL_VSYNC_LEAD_US` (5000) antes de su
vblank: a la pantalla de 99,65 Hz llegan 95/s con NVIDIA y 94/s con el GL de Apple, frente a 70–92/s sin él; con
cuadros de 14 ms, 64/s en los dos casos (31-dic).

macOS predice los vblanks de las ventanas OpenGL a 1/60 s, también en una pantalla de 99,65 Hz, y con vsync solo se ve
uno de cada dos cuadros. `nvggl_vsync.c` deja pasar un cuadro por refresco (Apple y NVIDIA). Medida: `tools/pantalla/ritmo.m`.
