# NVGGL: OpenGL renderer bundle (E4b)

GLEngine loads the renderer bundle named by the accelerator's `IOGLBundleName`. NVGA publishes Apple's
(`AppleMetalOpenGLRenderer`) by default and, when root chooses it, `../../../Library/GPUBundles/NVGGL` (the same relative
trick as NVGMetal's `MetalPluginName`).

- **E4b-0 (this):** `NVGGL.bundle` exports exactly Apple's 134 symbols. Each one forwards to Apple's code
  (`gen_forward.py` → x86_64 stubs; registers and caller stack untouched), so GL behaves as before. The first 16 calls
  of each entry point are logged with their arguments. For the setup entries, the log also shows the return value and
  which words behind each pointer changed. That tells us which argument of `gldPopulateContextDispatch` /
  `gldUpdateDispatch` is the 975-word dispatch table and what `gldAttachDrawable` / `gldPresentFramebufferData` carry.
- **E4b-1 (next):** with that, fill the table with NVIDIA's GL (`nvggl_fill_dispatch` + `nvg_egl_resolve`, as in E3a)
  and present through the IOSurface path of E4a.

Host test (Linux, CI): `sh gl/gld/nvggl/test_nvggl.sh`.

On the Mac (K1, NVGA >= 0.6.31 with Metal armed), one command; it always puts Apple's OpenGL back at the end:

```
gl/gld/nvggl/k1_nvggl.sh
```

Results in `~/xnu-nvg-work/nvggl-k1-<time>/resumen.txt`. `nvggl_publish apple|nvgl` sets NVGA's `nvga-gl` without
building nvga_ctl.

Undo by hand: `sudo gl/gld/nvggl/build/nvggl_publish apple` (and `sudo gl/gld/nvggl/nvggl_install.sh uninstall`).
