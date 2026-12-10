# GL0b §5 answers from the Mac (macOS 15.8.3, 24H241, x86_64)

Names only, for GL3 (gl/docs/00-diseno-gl-zink.md §5.3). Read 2026-12-10 without the K1 GPU stack.

- `AppleMetalOpenGLRenderer.exports.txt`: `nm -gU -arch x86_64` of
  /System/Library/Extensions/AppleMetalOpenGLRenderer.bundle/Contents/MacOS/AppleMetalOpenGLRenderer
  (on disk; sha256 prefix d28221ebb9df3e67). 134 symbols, 131 of them `gld*`.
- `GLEngine.exports.txt`: GLEngine lives only in the dyld shared cache in 24H241 (no file at
  /System/Library/Frameworks/OpenGL.framework/Versions/A/Resources/GLEngine.bundle/GLEngine), so `nm` cannot read it;
  `dyld_info -arch x86_64 -exports` of that path gives 20 symbols (`gle*`, `gli*`).

§5.1 (`nvg_caps_dump` with limits, subgroups and the five feature structs): built (CAPS_DUMP_BUILD PASS), not run:
it needs the independent K1 kernel (`NVG_INPROC REFUSED XnuNvgRM service absent`). Run on the next K1 boot:
`bash native/build_caps_dump.sh --run`.

§5.2 (Meson/Ninja): not on this Mac. No `meson`, `ninja`, `pkg-config` or Python `mako` (Mesa's generators need it);
no Homebrew. Python 3.9 and pip 21.2.4 from Xcode are present, so `pip3 install --user meson ninja mako` would be
enough, but nothing was installed without Isaac's OK. Mesa still documents `-Dmoltenvk-dir` as the way to point Zink
at the Vulkan library on macOS (docs.mesa3d.org/drivers/zink.html); which directory layout it expects for our
`libvulkan.1.dylib` is to be read from Mesa's meson.build once the tree is fetched.
