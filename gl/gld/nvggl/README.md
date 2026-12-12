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

On the Mac (K1, NVGA with the `nvgl` key):

```
bash gl/gld/nvggl/build_nvggl_macos.sh && sudo gl/gld/nvggl/nvggl_install.sh install && sudo nvga_ctl publish nvgl && gl/gld/nvggl/build/gld_spy_probe; log show --last 5m --style compact --predicate 'subsystem == "com.theformidable.xnu-nvg.gl"' > ~/xnu-nvg-work/nvggl-spy.log; sudo nvga_ctl publish applegl
```

Undo: `sudo nvga_ctl publish applegl` (and `sudo gl/gld/nvggl/nvggl_install.sh uninstall`).
