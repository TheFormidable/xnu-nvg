# GL-over-Metal repro (Firefox WebGL path)

Firefox does WebGL through Apple's OpenGL (GLEngine -> AppleMetalOpenGLRenderer -> NVGMetal).

- `gltri.c`: CGL context (legacy and 3.2 core), FBO with RGBA8 + DEPTH24, a triangle, glReadPixels. PASS (255 0 0 255) on NVGMetal.
- `glff.c [samples]`: Firefox-like backing: IOSurface color texture (CGLTexImageIOSurface2D, RECTANGLE),
  RGBA8 + DEPTH24_STENCIL8 renderbuffers (multisampled with `samples`), depth and stencil test, blit resolve.
  SIGSEGV with 4 and with 1 sample: NVGMetal logs
  `renderCommandEncoderWithDescriptor: programmable sample positions are not supported`
  (pass_desc, NVGMTLRender.m: `[d getSamplePositions:NULL count:0]`), returns nil, and
  GLDContextRec::beginRenderPass caches IMP = [nil methodForSelector:] = NULL; setRenderProgramUniforms then calls it
  (setVertexBytes:length:atIndex:) -> jump to 0. Same stack as Firefox's GPU process crash (3CC3C915).

Build: `clang -O1 -Wno-deprecated-declarations -Wno-four-char-constants -framework OpenGL -framework IOSurface -framework CoreFoundation glff.c -o glff`
