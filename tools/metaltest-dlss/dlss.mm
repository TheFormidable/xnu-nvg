// MetalTest - suite dlss: DLSS Super Resolution (todos los modos), DLAA, HDR, movimiento, Ray Reconstruction y
// Frame Generation (2x y multi-frame). Las entradas son sintéticas (escena analítica calculada en CPU), la referencia es
// la misma escena sobremuestreada y cada prueba compara el error de DLSS con el de no usarlo (bilineal, fotograma crudo,
// mezcla de los dos fotogramas). SR y DLAA van por MTLFXTemporalScaler; RR y FG por la entrada propia NVGMetalDLSS.h.
#include "NVGMetalDLSS.h"

static bool gGpuFault = false;  // runTest lo pone si sube un contador fatal (Xid): no se manda más DLSS

namespace dlss {

struct Img {
  int w = 0, h = 0;
  std::vector<float> p;  // RGB
  Img() {}
  Img(int w_, int h_) : w(w_), h(h_), p((size_t)w_ * h_ * 3) {}
  float *at(int x, int y) { return &p[((size_t)y * w + x) * 3]; }
  const float *at(int x, int y) const { return &p[((size_t)y * w + x) * 3]; }
};

static void rows(int h, void (^f)(int)) {
  dispatch_apply((size_t)h, dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^(size_t y) { f((int)y); });
}

// Escena en coordenadas de píxel de salida de una imagen de W x H: degradado, anillos de frecuencia creciente, damero
// girado y líneas finas. Las medidas son relativas a 1080 líneas.
static inline void scene(float x, float y, float W, float H, float *c) {
  const float s = 1080.0f / H, X = x * s, Y = y * s, Wn = W * s;
  c[0] = 0.15f + 0.6f * x / W;
  c[1] = 0.15f + 0.6f * y / H;
  c[2] = 0.45f;
  const float dx = X - 0.70f * Wn, dy = Y - 330.0f, r2 = dx * dx + dy * dy;
  if (r2 < 300.0f * 300.0f) {
    const float v = 0.5f + 0.42f * sinf(r2 * 0.002f);
    c[0] = v;
    c[1] = v;
    c[2] = 0.25f + 0.5f * v;
  }
  if (X > 0.06f * Wn && X < 0.40f * Wn && Y > 600.0f && Y < 1000.0f) {
    const float u = X * 0.9659f + Y * 0.2588f, v = -X * 0.2588f + Y * 0.9659f;
    const bool k = ((int)floorf(u / 11.0f) + (int)floorf(v / 11.0f)) & 1;
    c[0] = k ? 0.85f : 0.12f;
    c[1] = k ? 0.80f : 0.15f;
    c[2] = k ? 0.70f : 0.20f;
  }
  if (X > 0.52f * Wn && X < 0.94f * Wn && Y > 700.0f && Y < 1000.0f) {
    float t = fmodf(X * 0.80f + Y * 0.60f, 14.0f);
    if (t < 0) t += 14.0f;
    if (t < 2.5f) c[0] = 0.92f, c[1] = 0.92f, c[2] = 0.30f;
  }
}

// referencia: n x n muestras por píxel, desplazada (ox, oy) píxeles de salida (contenido que se mueve)
static Img truth(int W, int H, int n, float ox, float oy) {
  Img g(W, H);
  Img *out = &g;
  rows(H, ^(int y) {
    for (int x = 0; x < W; x++) {
      float a[3] = {0, 0, 0}, c[3];
      for (int j = 0; j < n; j++)
        for (int i = 0; i < n; i++) {
          scene(x + (i + 0.5f) / n - ox, y + (j + 0.5f) / n - oy, W, H, c);
          a[0] += c[0], a[1] += c[1], a[2] += c[2];
        }
      float *d = out->at(x, y);
      for (int k = 0; k < 3; k++) d[k] = a[k] / (n * n);
    }
  });
  return g;
}
// lo que dibuja un juego: una muestra por píxel en el centro más el jitter de la cámara (MetalFX: jitterOffset es menos
// el desplazamiento de la muestra respecto al centro)
static Img sample(int w, int h, int W, int H, float jx, float jy, float ox, float oy) {
  Img g(w, h);
  Img *out = &g;
  const float sx = (float)W / w, sy = (float)H / h;
  rows(h, ^(int y) {
    for (int x = 0; x < w; x++) scene((x + 0.5f - jx) * sx - ox, (y + 0.5f - jy) * sy - oy, W, H, out->at(x, y));
  });
  return g;
}
static Img bilinear(const Img &in, int W, int H) {
  Img g(W, H);
  Img *out = &g;
  const Img *src = &in;
  rows(H, ^(int y) {
    const float fy = (y + 0.5f) * src->h / H - 0.5f;
    const int y0 = std::max(0, (int)floorf(fy)), y1 = std::min(src->h - 1, y0 + 1);
    const float ty = std::min(1.0f, std::max(0.0f, fy - y0));
    for (int x = 0; x < W; x++) {
      const float fx = (x + 0.5f) * src->w / W - 0.5f;
      const int x0 = std::max(0, (int)floorf(fx)), x1 = std::min(src->w - 1, x0 + 1);
      const float tx = std::min(1.0f, std::max(0.0f, fx - x0));
      float *d = out->at(x, y);
      for (int k = 0; k < 3; k++)
        d[k] = (src->at(x0, y0)[k] * (1 - tx) + src->at(x1, y0)[k] * tx) * (1 - ty) +
               (src->at(x0, y1)[k] * (1 - tx) + src->at(x1, y1)[k] * tx) * ty;
    }
  });
  return g;
}
static double mae(const Img &a, const Img &b, int mx = 8, int my = 8) {
  double e = 0;
  size_t n = 0;
  for (int y = my; y < a.h - my; y++)
    for (int x = mx; x < a.w - mx; x++)
      for (int k = 0; k < 3; k++, n++) {
        const float d = fabsf(a.at(x, y)[k] - b.at(x, y)[k]);
        e += std::isfinite(d) ? d : 1e3;
      }
  return n ? e / n : 1e9;
}

// ---- texturas -----------------------------------------------------------------------------------------------------
static uint16_t half(float f) {
  union {
    float f;
    uint32_t u;
  } x = {f};
  const uint32_t s = (x.u >> 16) & 0x8000;
  const int e = (int)((x.u >> 23) & 0xff) - 112;
  if (e <= 0) return (uint16_t)s;
  if (e >= 31) return (uint16_t)(s | 0x7bff);
  return (uint16_t)(s | (e << 10) | ((x.u >> 13) & 0x3ff));
}
static float unhalf(uint16_t h) {
  const int e = (h >> 10) & 31;
  const float m = (h & 1023) / 1024.0f;
  const float v = e == 31 ? (h & 1023 ? NAN : INFINITY) : e ? ldexpf(1 + m, e - 15) : ldexpf(m, -14);
  return h & 0x8000 ? -v : v;
}
static NSUInteger bpp(MTLPixelFormat f) {
  switch (f) {
    case MTLPixelFormatRGBA16Float: return 8;
    case MTLPixelFormatR16Float: return 2;
    default: return 4;
  }
}
static id<MTLTexture> make(MTLPixelFormat f, int w, int h, MTLTextureUsage u) { return tex(f, w, h, u | MTLTextureUsageShaderRead); }
static void upload(id<MTLTexture> t, const void *data) {
  const NSUInteger n = bpp(t.pixelFormat), row = t.width * n;
  id<MTLBuffer> b = buf(row * t.height);
  memcpy(b.contents, data, row * t.height);
  id<MTLCommandBuffer> c = cmd(@"dlss upload");
  id<MTLBlitCommandEncoder> e = [c blitCommandEncoder];
  [e copyFromBuffer:b
             sourceOffset:0
        sourceBytesPerRow:row
      sourceBytesPerImage:row * t.height
               sourceSize:MTLSizeMake(t.width, t.height, 1)
                toTexture:t
         destinationSlice:0
         destinationLevel:0
        destinationOrigin:MTLOriginMake(0, 0, 0)];
  [e endEncoding];
  done(c);
}
// color lineal (escala 1 = SDR; > 1 = HDR) a RGBA8, BGRA8, RGB10A2 o RGBA16F
static void uploadColor(id<MTLTexture> t, const Img &g, float scale) {
  const size_t n = (size_t)g.w * g.h;
  if (t.pixelFormat == MTLPixelFormatRGBA16Float) {
    std::vector<uint16_t> d(n * 4);
    for (size_t i = 0; i < n; i++) {
      for (int k = 0; k < 3; k++) d[i * 4 + k] = half(g.p[i * 3 + k] * scale);
      d[i * 4 + 3] = half(1);
    }
    upload(t, d.data());
  } else if (t.pixelFormat == MTLPixelFormatRGB10A2Unorm) {
    std::vector<uint32_t> d(n);
    for (size_t i = 0; i < n; i++) {
      uint32_t v = 3u << 30;
      for (int k = 0; k < 3; k++) v |= (uint32_t)std::min(1023.0f, std::max(0.0f, g.p[i * 3 + k] * scale * 1023 + 0.5f)) << (10 * k);
      d[i] = v;
    }
    upload(t, d.data());
  } else {
    const bool bgr = t.pixelFormat == MTLPixelFormatBGRA8Unorm;
    std::vector<uint8_t> d(n * 4);
    for (size_t i = 0; i < n; i++) {
      for (int k = 0; k < 3; k++) d[i * 4 + (bgr ? 2 - k : k)] = (uint8_t)std::min(255.0f, std::max(0.0f, g.p[i * 3 + k] * scale * 255 + 0.5f));
      d[i * 4 + 3] = 255;
    }
    upload(t, d.data());
  }
}
static void fill(id<MTLTexture> t, float a, float b = 0, float c = 0, float d = 0) {
  const size_t n = t.width * t.height;
  const float v[4] = {a, b, c, d};
  if (t.pixelFormat == MTLPixelFormatR32Float || t.pixelFormat == MTLPixelFormatDepth32Float) {
    std::vector<float> x(n, a);
    upload(t, x.data());
  } else if (t.pixelFormat == MTLPixelFormatRG16Float || t.pixelFormat == MTLPixelFormatR16Float ||
             t.pixelFormat == MTLPixelFormatRGBA16Float) {
    const size_t ch = t.pixelFormat == MTLPixelFormatR16Float ? 1 : t.pixelFormat == MTLPixelFormatRG16Float ? 2 : 4;
    std::vector<uint16_t> x(n * ch);
    for (size_t i = 0; i < n * ch; i++) x[i] = half(v[i % ch]);
    upload(t, x.data());
  } else {
    std::vector<uint8_t> x(n * 4);
    for (size_t i = 0; i < n * 4; i++) x[i] = (uint8_t)(v[i % 4] * 255 + 0.5f);
    upload(t, x.data());
  }
}
static Img readImg(id<MTLTexture> t, float scale) {
  const NSUInteger n = bpp(t.pixelFormat);
  id<MTLCommandBuffer> c = cmd(@"dlss readback");
  id<MTLBuffer> b = readback(c, t, 0, 0, n);
  done(c);
  const NSUInteger row = rowBytes(t.width, n);
  Img g((int)t.width, (int)t.height);
  const bool ten = t.pixelFormat == MTLPixelFormatRGB10A2Unorm, bgr = t.pixelFormat == MTLPixelFormatBGRA8Unorm;
  for (int y = 0; y < g.h; y++) {
    const uint8_t *src = (const uint8_t *)b.contents + (size_t)y * row;
    for (int x = 0; x < g.w; x++)
      for (int k = 0; k < 3; k++)
        g.at(x, y)[k] = (n == 8 ? unhalf(((const uint16_t *)src)[x * 4 + k])
                         : ten  ? ((((const uint32_t *)src)[x] >> (10 * k)) & 1023) / 1023.0f
                                : src[x * 4 + (bgr ? 2 - k : k)] / 255.0f) / scale;
  }
  return g;
}

// ---- tiempos ------------------------------------------------------------------------------------------------------
struct Timing {
  double first = -1, sum = 0;
  int n = 0;
  bool wall = false;
  void run(id<MTLCommandBuffer> c, double t0) {
    double ms = 0;
    @try {
      ms = done(c);
    } @catch (NSException *x) {  // un error de la GPU (no de codificación) para la suite: los contadores no existen en todo macOS
      if (c.status == MTLCommandBufferStatusError && c.error.code != MTLCommandBufferErrorInvalidResource) gGpuFault = true;
      @throw;
    }
    if (ms <= 0) ms = nowMs() - t0, wall = true;  // el driver no dio tiempo de GPU
    if (first < 0)
      first = ms;
    else
      sum += ms, n++;
  }
  double mean() const { return n ? sum / n : first; }
  NSString *text() const {
    metric(@"eval_ms", mean());
    metric(@"eval_ms_first", first);
    return fmt(@"%.2f ms/eval%s (primera %.1f ms)", mean(), wall ? " de pared" : "", first);
  }
};

static void usable() {
  if (gGpuFault) skip(@"hubo un fallo de GPU (Xid) en una prueba anterior: no se manda más trabajo DLSS");
}
static float halton(int i, int b) {
  float f = 1, r = 0;
  for (; i > 0; i /= b) f /= b, r += f * (i % b);
  return r;
}

// ---- Super Resolution y DLAA --------------------------------------------------------------------------------------
static NSString *sr(double scale, bool hdr, bool moving) {
  usable();
  const int W = (int)opt.w, H = (int)opt.h;
  const bool dlaa = scale == 1.0;
  const int w = (int)lround(W / scale), h = (int)lround(H / scale);
  MTLFXTemporalScalerDescriptor *d = [MTLFXTemporalScalerDescriptor new];
  d.inputWidth = w, d.inputHeight = h, d.outputWidth = W, d.outputHeight = H;
  d.colorTextureFormat = hdr ? MTLPixelFormatRGBA16Float : MTLPixelFormatRGBA8Unorm;
  d.depthTextureFormat = MTLPixelFormatDepth32Float;
  d.motionTextureFormat = MTLPixelFormatRG16Float;
  d.outputTextureFormat = d.colorTextureFormat;
  id<MTLFXTemporalScaler> s = [d newTemporalScalerWithDevice:dev];
  require(s != nil, fmt(@"MetalFX no creó el escalador %dx%d -> %dx%d (DLSS no disponible: ver el log de NVGMetal)", w, h, W, H));
  NSString *cls = NSStringFromClass([(id)s class]);
  require([cls hasPrefix:@"NVG"], fmt(@"el escalador es %@, no el de DLSS de NVGMetal", cls));
  id<MTLTexture> color = make(d.colorTextureFormat, w, h, s.colorTextureUsage);
  id<MTLTexture> depth = make(d.depthTextureFormat, w, h, s.depthTextureUsage);
  id<MTLTexture> motion = make(d.motionTextureFormat, w, h, s.motionTextureUsage);
  id<MTLTexture> out = make(d.outputTextureFormat, W, H, s.outputTextureUsage);
  const float peak = hdr ? 4.0f : 1.0f, vx = moving ? 5.0f : 0, vy = moving ? 3.0f : 0;
  fill(depth, 0.5f);
  fill(motion, -vx * w / W, -vy * h / H);  // píxeles de entrada, de este fotograma al anterior
  const int phases = std::max(8, (int)lround(8 * scale * scale)), frames = std::max(48, phases * 2);
  Timing t;
  Img raw;
  for (int f = 0; f < frames; f++) {
    const float jx = halton(f % phases + 1, 2) - 0.5f, jy = halton(f % phases + 1, 3) - 0.5f;
    Img in = sample(w, h, W, H, jx, jy, vx * f, vy * f);
    uploadColor(color, in, peak);
    if (f == frames - 1) raw = std::move(in);
    const double t0 = nowMs();
    id<MTLCommandBuffer> c = cmd(@"dlss sr");
    s.colorTexture = color, s.depthTexture = depth, s.motionTexture = motion, s.outputTexture = out;
    s.inputContentWidth = w, s.inputContentHeight = h;
    s.jitterOffsetX = jx, s.jitterOffsetY = jy;
    s.motionVectorScaleX = 1, s.motionVectorScaleY = 1;
    s.depthReversed = NO;
    s.reset = f == 0;
    [s encodeToCommandBuffer:c];
    t.run(c, t0);
  }
  const Img got = readImg(out, peak), ref = truth(W, H, 4, vx * (frames - 1), vy * (frames - 1));
  const Img base = bilinear(raw, W, H);
  const int mg = moving ? 32 : 8;
  const double e = mae(got, ref, mg, mg), eb = mae(base, ref, mg, mg);
  metric(@"mae", e);
  metric(@"mae_sin_dlss", eb);
  metric(@"input_width", w);
  metric(@"input_height", h);
  NSString *extra = @"";
  if (hdr) {
    double mo = 0, mr = 0;
    float top = 0;
    for (size_t i = 0; i < got.p.size(); i++) mo += got.p[i], mr += ref.p[i], top = std::max(top, got.p[i] * peak);
    metric(@"mean_ratio", mo / mr);
    metric(@"max_out", top);
    extra = fmt(@", media/ref %.3f, máximo %.2f", mo / mr, top);
    require(top > 2.0f && fabs(mo / mr - 1) < 0.05, fmt(@"HDR recortado o con exposición cambiada: media/ref %.3f, máximo %.2f (espera > 2)", mo / mr, top));
  }
  NSString *r = fmt(@"%dx%d -> %dx%d, %d fotogramas, error %.4f (%s %.4f)%@, %@", w, h, W, H, frames, e,
                    dlaa ? "sin DLAA" : "bilineal", eb, extra, t.text());
  require(e < 0.9 * eb && e < 0.06, fmt(@"el error no mejora lo suficiente (límite %.4f y 0.0600): %@", 0.9 * eb, r));
  return r;
}

// ---- Ray Reconstruction -------------------------------------------------------------------------------------------
static inline float noise(int x, int y, int f) {  // 0..1, reproducible
  uint32_t h = (uint32_t)x * 0x8da6b343u ^ (uint32_t)y * 0xd8163841u ^ (uint32_t)(f + 1) * 0xcb1ab31fu;
  h ^= h >> 13;
  h *= 0x5bd1e995u;
  h ^= h >> 15;
  return (h & 0xffffff) / 16777216.0f;
}
static NSString *rr(double scale, bool hwDepth) {
  usable();
  if (![dev respondsToSelector:@selector(nvg_newDenoisedScalerWithInputWidth:inputHeight:outputWidth:outputHeight:)])
    skip(@"el dispositivo no tiene la entrada de Ray Reconstruction (NVGMetalDLSS.h): NVGMetal anterior a bdb14a5");
  const int W = (int)opt.w, H = (int)opt.h, w = (int)lround(W / scale), h = (int)lround(H / scale);
  id<NVGDenoisedScaler> s = [(id<NVGMetalDLSSDevice>)dev nvg_newDenoisedScalerWithInputWidth:w inputHeight:h outputWidth:W outputHeight:H];
  require(s != nil, fmt(@"NVGMetal no ofrece Ray Reconstruction %dx%d -> %dx%d (ver su log: falta NGX, dlssd o el modo)", w, h, W, H));
  const MTLTextureUsage rd = MTLTextureUsageShaderRead;
  id<MTLTexture> color = make(MTLPixelFormatRGBA16Float, w, h, rd);
  id<MTLTexture> depth = make(hwDepth ? MTLPixelFormatDepth32Float : MTLPixelFormatR32Float, w, h, rd);
  id<MTLTexture> motion = make(MTLPixelFormatRG16Float, w, h, rd);
  id<MTLTexture> normal = make(MTLPixelFormatRGBA16Float, w, h, rd);
  id<MTLTexture> diffuse = make(MTLPixelFormatRGBA8Unorm, w, h, rd);
  id<MTLTexture> specular = make(MTLPixelFormatRGBA8Unorm, w, h, rd);
  id<MTLTexture> rough = make(MTLPixelFormatR16Float, w, h, rd);
  id<MTLTexture> hit = make(MTLPixelFormatR16Float, w, h, rd);
  id<MTLTexture> out = make(MTLPixelFormatRGBA16Float, W, H, MTLTextureUsageShaderWrite);
  const float zn = 0.1f, zf = 1000.0f, z = 10.0f;
  fill(depth, hwDepth ? zf / (zf - zn) - zn * zf / ((zf - zn) * z) : z);
  fill(motion, 0, 0);
  fill(normal, 0, 0, -1, 0);
  fill(specular, 0.04f, 0.04f, 0.04f, 1);
  fill(rough, 0.5f);
  fill(hit, z);
  simd_float4x4 proj = {{{(float)H / W, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, zf / (zf - zn), 1}, {0, 0, -zn * zf / (zf - zn), 0}}};
  const int phases = std::max(8, (int)lround(8 * scale * scale)), frames = std::max(48, phases * 2);
  Timing t;
  Img noisy;
  for (int f = 0; f < frames; f++) {
    const float jx = halton(f % phases + 1, 2) - 0.5f, jy = halton(f % phases + 1, 3) - 0.5f;
    Img albedo = sample(w, h, W, H, jx, jy, 0, 0);
    uploadColor(diffuse, albedo, 1);
    for (int y = 0; y < h; y++)
      for (int x = 0; x < w; x++) {
        const float light = 0.4f + 1.2f * noise(x, y, f);  // media 1, como un trazado con pocas muestras
        for (int k = 0; k < 3; k++) albedo.at(x, y)[k] *= light;
      }
    uploadColor(color, albedo, 1);
    if (f == frames - 1) noisy = std::move(albedo);
    const double t0 = nowMs();
    id<MTLCommandBuffer> c = cmd(@"dlss rr");
    s.colorTexture = color, s.depthTexture = depth, s.motionTexture = motion, s.outputTexture = out;
    s.normalTexture = normal, s.diffuseAlbedoTexture = diffuse, s.specularAlbedoTexture = specular;
    s.roughnessTexture = rough, s.specularHitDistanceTexture = hit;
    s.motionVectorScaleX = 1, s.motionVectorScaleY = 1;
    s.jitterOffsetX = jx, s.jitterOffsetY = jy;
    s.preExposure = 1;
    s.hardwareDepth = hwDepth;
    s.worldToViewMatrix = matrix_identity_float4x4;
    s.viewToClipMatrix = proj;
    s.shouldResetHistory = f == 0;
    [s encodeToCommandBuffer:c];
    t.run(c, t0);
  }
  const Img got = readImg(out, 1), ref = truth(W, H, 4, 0, 0), base = bilinear(noisy, W, H);
  const double e = mae(got, ref), eb = mae(base, ref);
  metric(@"mae", e);
  metric(@"mae_sin_dlss", eb);
  NSString *r = fmt(@"%dx%d -> %dx%d, ruido ±60 %%, %d fotogramas, error %.4f (con ruido %.4f), %@", w, h, W, H, frames, e, eb, t.text());
  require(e < 0.5 * eb && e < 0.07, fmt(@"no quita el ruido lo suficiente (límite %.4f y 0.0700): %@", 0.5 * eb, r));
  return r;
}

// ---- Frame Generation ---------------------------------------------------------------------------------------------
// Dos fotogramas reales seguidos; el generado i de n se compara con la escena en el instante intermedio i/(n+1), frente
// a repetir un fotograma y a mezclar los dos.
enum FgColor { RGBA8, BGRA8, HDR10, FP16 };
// HDR10: la escena como 0..1000 cd/m² codificados con PQ (SMPTE ST 2084), que es como lo presenta un juego
static void toPq(Img &g) {
  for (float &v : g.p) {
    const float m = powf(std::max(0.0f, v) * 0.1f, 0.1593017578125f);
    v = powf((0.8359375f + 18.8515625f * m) / (1 + 18.6875f * m), 78.84375f);
  }
}
static NSString *fg(FgColor kind, bool halfGuides, bool multi) {
  usable();
  if (![dev respondsToSelector:@selector(nvg_maxGeneratedFrames)])
    skip(@"el dispositivo no tiene la entrada de Frame Generation (NVGMetalDLSS.h): NVGMetal anterior a bdb14a5");
  id<NVGMetalDLSSDevice> dd = (id<NVGMetalDLSSDevice>)dev;
  const NSUInteger maxGen = [dd nvg_maxGeneratedFrames];
  require(maxGen > 0, @"nvg_maxGeneratedFrames = 0: DLSS Frame Generation no está disponible (sonda NGX v5 y libnvidia-ngx-dlssg en el bundle; ver el log)");
  metric(@"max_generated_frames", maxGen);
  if (multi && maxGen < 2) skip(@"nvg_maxGeneratedFrames = 1: solo 2x en esta tarjeta/driver");
  const int count = multi ? (int)std::min<NSUInteger>(maxGen, 3) : 1;
  const int W = (int)opt.w, H = (int)opt.h, w = halfGuides ? W / 2 : W, h = halfGuides ? H / 2 : H;
  id<NVGFrameInterpolator> s = [dd nvg_newFrameInterpolatorWithWidth:W height:H inputWidth:w inputHeight:h];
  require(s != nil, @"NVGMetal no creó el interpolador (ver su log)");
  const bool hdr = kind == FP16;
  const MTLPixelFormat cf = kind == FP16    ? MTLPixelFormatRGBA16Float
                            : kind == HDR10 ? MTLPixelFormatRGB10A2Unorm
                            : kind == BGRA8 ? MTLPixelFormatBGRA8Unorm
                                            : MTLPixelFormatRGBA8Unorm;
  const MTLTextureUsage rd = MTLTextureUsageShaderRead;
  id<MTLTexture> ring[2] = {make(cf, W, H, rd), make(cf, W, H, rd)};
  id<MTLTexture> depth = make(MTLPixelFormatR32Float, w, h, rd), motion = make(MTLPixelFormatRG16Float, w, h, rd);
  id<MTLTexture> out = make(cf, W, H, MTLTextureUsageShaderWrite);
  const float peak = hdr ? 4.0f : 1.0f, shift = 24.0f * W / 1920;
  fill(depth, 0.5f);
  fill(motion, -shift * w / W, 0);  // píxeles de la textura de movimiento, de este fotograma al anterior
  const int real = 10;
  Timing t;
  std::vector<Img> got;
  Img prevImg, curImg;
  for (int n = 0; n < real; n++) {
    Img frame = truth(W, H, 2, shift * n, 0);
    if (kind == HDR10) toPq(frame);
    uploadColor(ring[n & 1], frame, peak);
    if (n == real - 2) prevImg = frame;
    if (n == real - 1) curImg = frame;
    if (!n) continue;
    for (int i = 1; i <= count; i++) {
      const double t0 = nowMs();
      id<MTLCommandBuffer> c = cmd(@"dlss fg");
      s.colorTexture = ring[n & 1], s.prevColorTexture = ring[(n - 1) & 1];
      s.depthTexture = depth, s.motionTexture = motion, s.outputTexture = out;
      s.motionVectorScaleX = 1, s.motionVectorScaleY = 1;
      s.jitterOffsetX = 0, s.jitterOffsetY = 0;
      s.nearPlane = 0.1f, s.farPlane = 1000, s.fieldOfView = 60, s.aspectRatio = (float)W / H;
      s.depthReversed = NO;
      s.shouldResetHistory = NO;
      s.multiFrameCount = count, s.multiFrameIndex = i;
      [s encodeToCommandBuffer:c];
      t.run(c, t0);
      if (n == real - 1) got.push_back(readImg(out, peak));
    }
  }
  const int mg = (int)shift + 8;
  Img blend(W, H);
  for (size_t k = 0; k < blend.p.size(); k++) blend.p[k] = 0.5f * (prevImg.p[k] + curImg.p[k]);
  NSMutableString *per = [NSMutableString string];
  bool ok = true;
  double worst = 0;
  for (int i = 1; i <= count; i++) {
    const float at = (real - 2) + (float)i / (count + 1);
    Img ref = truth(W, H, 2, shift * at, 0);
    if (kind == HDR10) toPq(ref);
    const double e = mae(got[i - 1], ref, mg, 8), eb = mae(blend, ref, mg, 8), ep = mae(prevImg, ref, mg, 8),
                 ec = mae(curImg, ref, mg, 8), still = std::min(std::min(eb, ep), ec);
    metric(fmt(@"mae_%d_of_%d", i, count), e);
    metric(fmt(@"mae_sin_dlss_%d_of_%d", i, count), still);
    double mo = 0, mr = 0;
    for (size_t k = 0; k < ref.p.size(); k++) mo += got[i - 1].p[k], mr += ref.p[k];
    [per appendFormat:@" [%d/%d error %.4f, sin generar %.4f, media/ref %.3f]", i, count, e, still, mo / mr];
    if (hdr) {
      float top = 0;
      for (float v : got[i - 1].p) top = std::max(top, v * peak);
      metric(@"max_out", top);
      /* NVIDIA's DLSS-FG guide: input must be display-ready; scRGB and scene-linear FP16 are not supported */
      if (top <= 1.5f) skip(fmt(@"límite de NVIDIA: DLSS-G no admite RGBA16F lineal/scRGB (recorta a %.2f); HDR va en HDR10", top));
    }
    ok = ok && e < 0.6 * still && e < 0.06;
    worst = std::max(worst, e);
  }
  metric(@"mae", worst);
  NSString *r = fmt(@"%dx%d, depth y movimiento %dx%d, %dx, desplazamiento %.0f px:%@, %@", W, H, w, h, count + 1, shift, per, t.text());
  require(ok, fmt(@"el fotograma generado no está donde debe (límite 0.6 x sin generar y 0.0600): %@", r));
  return r;
}

}  // namespace dlss

static void registerDlss() {
  // escala de render de cada modo de DLSS (salida = --width x --height)
  reg("dlss", "dlss_sr_quality", [] { return dlss::sr(1.5, false, false); });
  reg("dlss", "dlss_sr_balanced", [] { return dlss::sr(1.0 / 0.58, false, false); });
  reg("dlss", "dlss_sr_performance", [] { return dlss::sr(2.0, false, false); });
  reg("dlss", "dlss_sr_ultra_performance", [] { return dlss::sr(3.0, false, false); });
  reg("dlss", "dlss_dlaa", [] { return dlss::sr(1.0, false, false); });
  reg("dlss", "dlss_sr_hdr", [] { return dlss::sr(1.5, true, false); });
  reg("dlss", "dlss_sr_motion", [] { return dlss::sr(1.5, false, true); });
  reg("dlss", "dlss_rr_dlaa", [] { return dlss::rr(1.0, false); });
  reg("dlss", "dlss_rr_quality", [] { return dlss::rr(1.5, false); });
  reg("dlss", "dlss_rr_performance", [] { return dlss::rr(2.0, false); });
  reg("dlss", "dlss_rr_hw_depth", [] { return dlss::rr(1.5, true); });
  reg("dlss", "dlss_fg_2x", [] { return dlss::fg(dlss::RGBA8, false, false); });
  reg("dlss", "dlss_fg_bgra8", [] { return dlss::fg(dlss::BGRA8, false, false); });
  reg("dlss", "dlss_fg_hdr10", [] { return dlss::fg(dlss::HDR10, false, false); });
  reg("dlss", "dlss_fg_hdr_fp16", [] { return dlss::fg(dlss::FP16, false, false); });
  reg("dlss", "dlss_fg_half_res_motion", [] { return dlss::fg(dlss::RGBA8, true, false); });
  reg("dlss", "dlss_fg_multi", [] { return dlss::fg(dlss::RGBA8, false, true); });
}
