# GL0b §5 answers from the Mac (macOS 15.8.3, 24H241, x86_64)

Names only, for GL3 (2508c38b:docs/historico/00-diseno-gl-zink.md §5.3). Read 2026-12-10 without the K1 GPU stack.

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

GL3a (`dispatch-map.json`, from `python3 -I gl/gld/gen_dispatch.py --headers <SDK>/OpenGL.framework/Headers`): the
SDK's GLIFunctionDispatch has 975 members (the reference driver's count); 770 are reached by a CGLMacro.h name (macros and their
aliases), 205 by none: mostly GL 3.1-4.1 core entries CGLMacro.h never spells (samplers, program pipelines,
ProgramUniform*, the double-precision uniforms, tessellation, transform feedback 2/3, viewport arrays, TexStorage*,
subroutines, program binaries) plus a few vendor ones (NV combiners, ATI PN triangles, APPLE responsible process).
Those need another source of names (gl3.h's prototypes) before GL 4.1 can be served.

GL3b (#174, header prototypes as a second source of names): 968 of the 975 members are reached (198 only through a
prototype of gl.h/gl3.h/glext.h), 7 by no name: sample_pass, bind/delete/gen/is_vertex_array_ARB,
label_object_with_responsible_process_APPLE, multi_draw_elements_indirect_APPLE. dispatch-map.json is now GL3b's; its
.inc compiles with -Werror against the 24H241 SDK.
