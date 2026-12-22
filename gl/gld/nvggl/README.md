# NVGGL: OpenGL renderer bundle (E4b)

> **Nota (22-dic-2026):** Describe la etapa E4b-0. Hoy NVGGL sirve el GL propietario de NVIDIA a las apps; ver [gl/README.md](../../README.md). El estado actual está en el [README](../../../README.md) y lo que falta en [PENDIENTES](../../../docs/PENDIENTES.md).

GLEngine loads the renderer bundle named by the accelerator's `IOGLBundleName`. NVGA publishes Apple's
(`AppleMetalOpenGLRenderer`) by default and, when root chooses it, `../../../Library/GPUBundles/NVGGL` (the same relative
trick as NVGMetal's `MetalPluginName`).

- **E4b-0 (this):** `NVGGL.bundle` exports exactly Apple's 134 symbols. Each one forwards to Apple's code
  (`gen_forward.py` → x86_64 stubs; registers and caller stack untouched), so GL behaves as before. The first 16 calls
  of each entry point are logged with their arguments. For the setup entries, the log also shows the return value and
  which words behind each pointer changed. That tells us which argument of `gldPopulateContextDispatch` /
  `gldUpdateDispatch` is the 975-word dispatch table and what `gldAttachDrawable` / `gldPresentFramebufferData` carry.
- **E4b-1:** `libnvggl_nv.dylib` (`nvggl_nvidia.c`), which the bundle dlopens in every app (system processes, i.e.
  executables under /System/Library, /usr, /bin, /sbin, /Library/Apple, keep Apple's GL; `NVGGL.apps` only holds
  overrides: `-NAME`, `NAME [present] [DYLIB]`, `*off`), opens NVIDIA's runtime at the first drawable and fills the CGL context's table with NVIDIA's GL (`nvggl_fill_dispatch` + `nvg_egl_resolve`, as in
  E3a). Framebuffer 0 is an NVIDIA FBO of the drawable's size; `present` copies it into Apple's drawable at each flush
  (CPU copy for now; the IOSurface path of E4a next). K1 so far: the probe reports "NVIDIA GeForce RTX 5050/PCIe/SSE2".

Host test (Linux, CI): `sh gl/gld/nvggl/test_nvggl.sh`.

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
