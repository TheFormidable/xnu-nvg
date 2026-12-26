/* SPDX-License-Identifier: GPL-3.0-only
 * nvgpix: píxeles de apps reales en el Mac (lo usa apps_pixeles.sh; el análisis está en pix_core.c/pix_eval.c).
 *   nvgpix ventana NOMBRE|PID             id, ancho y alto de la ventana visible más grande de la app (capa 0)
 *   nvgpix analiza IMG.png [--tol N]      estadísticas y patrones NVG encontrados
 *   nvgpix compara A.png B.png [--tol N] [--ventana ventana.txt]  fracción de píxeles distintos
 *   nvgpix recorta DIR IN.png OUT.png     la ventana de DIR/ventana.txt sacada de una captura de pantalla completa
 *   nvgpix serie MODO DIR [--paneles N] [--video P,Q] [--esperado HEX] [--comp C] [--fila F] [--etiquetas a,b] [--oro ORO.png]
 *                                         veredicto de DIR/f*.png (orden de nombre) en líneas CHECK de tools/tanda
 * Se compara en el espacio de color de la captura (el de la pantalla): la paleta esperada se lleva ahí con ColorSync,
 * porque los colores sRGB fuera de la gama del monitor se recortan al dibujar y no se pueden recuperar. */
#import <Foundation/Foundation.h>
#import <CoreGraphics/CoreGraphics.h>
#import <ImageIO/ImageIO.h>
#include "pix_core.h"
#include "pix_eval.h"

static uint8_t g_exp[PIX_PAL][3];
static CGColorSpaceRef g_exp_cs;

/* paleta esperada vista en el espacio de color cs (mismo emparejamiento ColorSync que hace la app al dibujar sRGB) */
static void expected_for(CGColorSpaceRef cs)
{
    if (g_exp_cs && CFEqual(g_exp_cs, cs)) return;
    if (g_exp_cs) CGColorSpaceRelease(g_exp_cs);
    g_exp_cs = CGColorSpaceRetain(cs);
    CGColorSpaceRef srgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    for (int i = 0; i < PIX_PAL; i++) {
        uint8_t s[3]; pix_palette(i, s);
        CGFloat comp[4] = { s[0] / 255.0, s[1] / 255.0, s[2] / 255.0, 1 };
        CGColorRef c = CGColorCreate(srgb, comp), m = c ? CGColorCreateCopyByMatchingToColorSpace(cs, kCGRenderingIntentDefault, c, NULL) : NULL;
        const CGFloat *k = m ? CGColorGetComponents(m) : NULL;
        for (int j = 0; j < 3; j++) { double v = k ? k[j] : comp[j]; g_exp[i][j] = (uint8_t)(v < 0 ? 0 : v > 1 ? 255 : v * 255 + 0.5); }
        if (m) CGColorRelease(m);
        if (c) CGColorRelease(c);
    }
    CGColorSpaceRelease(srgb);
    pix_set_expected(g_exp);
}

/* recorte (puntos de pantalla) que se aplica a cada captura de pantalla completa: la ventana de la app tal como se ve */
static int g_crop, g_cx, g_cy, g_cw, g_ch;
static uint8_t *crop(uint8_t *px, int *w, int *h)
{
    if (!g_crop) return px;
    CGRect db = CGDisplayBounds(CGMainDisplayID());
    double s = db.size.width > 0 ? *w / db.size.width : 1;   /* píxeles por punto (Retina = 2) */
    int x0 = (int)(g_cx * s), y0 = (int)(g_cy * s), cw = (int)(g_cw * s), ch = (int)(g_ch * s);
    if (x0 < 0) { cw += x0; x0 = 0; }
    if (y0 < 0) { ch += y0; y0 = 0; }
    if (x0 + cw > *w) cw = *w - x0;
    if (y0 + ch > *h) ch = *h - y0;
    if (cw < 16 || ch < 16) return px;
    uint8_t *o = malloc((size_t)cw * ch * 4);
    for (int y = 0; y < ch; y++) memcpy(o + (size_t)y * cw * 4, px + ((size_t)(y0 + y) * *w + x0) * 4, (size_t)cw * 4);
    free(px); *w = cw; *h = ch;
    return o;
}

/* píxeles en el espacio de color de la propia captura (el de la pantalla), sin pasar por sRGB */
static uint8_t *load_nvgf(const char *path, int *w, int *h)   /* volcado del drawable de NVGMetal (NVGMTLDiagDump.m) */
{
    FILE *f = fopen(path, "rb"); uint32_t hd[4]; uint8_t *px = NULL;
    if (!f) return NULL;
    if (fread(hd, 4, 4, f) == 4 && hd[0] == 0x4647564e && hd[1] && hd[2] && hd[1] <= 16384 && hd[2] <= 16384) {
        size_t n = (size_t)hd[1] * hd[2] * 4; px = malloc(n);
        if (px && fread(px, 1, n, f) != n) { free(px); px = NULL; }
        *w = (int)hd[1]; *h = (int)hd[2];
    }
    fclose(f);
    if (px) { CGColorSpaceRef s = CGColorSpaceCreateWithName(kCGColorSpaceSRGB); expected_for(s); CGColorSpaceRelease(s); }
    return px;
}

static uint8_t *load(const char *path, int *w, int *h)
{
    size_t l = strlen(path);
    if (l > 5 && !strcmp(path + l - 5, ".nvgf")) return load_nvgf(path, w, h);
    CFURLRef u = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)path, strlen(path), false);
    CGImageSourceRef src = u ? CGImageSourceCreateWithURL(u, NULL) : NULL;
    if (u) CFRelease(u);
    CGImageRef img = src ? CGImageSourceCreateImageAtIndex(src, 0, NULL) : NULL;
    if (src) CFRelease(src);
    if (!img) return NULL;
    *w = (int)CGImageGetWidth(img); *h = (int)CGImageGetHeight(img);
    uint8_t *px = calloc((size_t)*w * *h, 4);
    CGColorSpaceRef ics = CGImageGetColorSpace(img), cs;
    if (ics && CGColorSpaceGetModel(ics) == kCGColorSpaceModelRGB && CGColorSpaceSupportsOutput(ics)) cs = CGColorSpaceRetain(ics);
    else cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    expected_for(cs);
    CGContextRef cx = CGBitmapContextCreate(px, *w, *h, 8, (size_t)*w * 4, cs, kCGImageAlphaNoneSkipLast | kCGBitmapByteOrder32Big);
    if (cx) {
        CGContextSetRGBFillColor(cx, 0, 0, 0, 1); CGContextFillRect(cx, CGRectMake(0, 0, *w, *h));
        CGContextDrawImage(cx, CGRectMake(0, 0, *w, *h), img);
        CGContextRelease(cx);
    }
    CGColorSpaceRelease(cs); CGImageRelease(img);
    if (!cx) { free(px); return NULL; }
    return crop(px, w, h);
}

static int cmd_window(const char *name)   /* NOMBRE del dueño (traducido) o su pid */
{
    char *end; long pid = strtol(name, &end, 10); if (*end || !*name) pid = -1;
    CFArrayRef l = CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID);
    long best = -1; double area = 0; int bw = 0, bh = 0, bx = 0, by = 0;
    for (NSDictionary *d in (__bridge NSArray *)l) {
        if (pid >= 0) { if ([d[(id)kCGWindowOwnerPID] longValue] != pid) continue; }
        else {
            NSString *own = d[(id)kCGWindowOwnerName];
            if (!own || [own rangeOfString:@(name) options:NSCaseInsensitiveSearch].location == NSNotFound) continue;
        }
        if ([d[(id)kCGWindowLayer] intValue] != 0 || [d[(id)kCGWindowAlpha] doubleValue] <= 0) continue;
        CGRect r; if (!CGRectMakeWithDictionaryRepresentation((__bridge CFDictionaryRef)d[(id)kCGWindowBounds], &r)) continue;
        if (r.size.width * r.size.height > area) { area = r.size.width * r.size.height; best = [d[(id)kCGWindowNumber] longValue]; bw = (int)r.size.width; bh = (int)r.size.height; bx = (int)r.origin.x; by = (int)r.origin.y; }
    }
    if (l) CFRelease(l);
    if (best < 0) return 1;
    printf("%ld %d %d %d %d\n", best, bw, bh, bx, by);   /* id ancho alto x y (puntos de pantalla) */
    return 0;
}

static void read_window(const char *file)   /* ventana.txt: id ancho alto x y */
{
    FILE *vf = fopen(file, "r"); long id;
    if (vf) { if (fscanf(vf, "%ld %d %d %d %d", &id, &g_cw, &g_ch, &g_cx, &g_cy) == 5) g_crop = 1; fclose(vf); }
}

/* recorta DIR IN.png OUT.png: la ventana de DIR/ventana.txt, en PNG con el espacio de color de la captura */
static int cmd_crop(const char *dir, const char *in, const char *out)
{
    char vt[1024]; snprintf(vt, sizeof vt, "%s/ventana.txt", dir); read_window(vt);
    int w, h; uint8_t *px = load(in, &w, &h);
    g_crop = 0;
    if (!px) return 1;
    CGColorSpaceRef cs = g_exp_cs ? CGColorSpaceRetain(g_exp_cs) : CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef cx = CGBitmapContextCreate(px, w, h, 8, (size_t)w * 4, cs, kCGImageAlphaNoneSkipLast | kCGBitmapByteOrder32Big);
    CGImageRef img = cx ? CGBitmapContextCreateImage(cx) : NULL;
    CFURLRef u = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)out, strlen(out), false);
    CGImageDestinationRef d = (u && img) ? CGImageDestinationCreateWithURL(u, CFSTR("public.png"), 1, NULL) : NULL;
    int ok = 0;
    if (d) { CGImageDestinationAddImage(d, img, NULL); ok = CGImageDestinationFinalize(d); CFRelease(d); }
    if (u) CFRelease(u);
    if (img) CGImageRelease(img);
    if (cx) CGContextRelease(cx);
    CGColorSpaceRelease(cs); free(px);
    return ok ? 0 : 1;
}

static int cmd_analyze(const char *path, int tol)
{
    int w, h; uint8_t *px = load(path, &w, &h);
    if (!px) { printf("no se puede leer %s\n", path); return 1; }
    pix_img im = { w, h, px }; pix_stats s; pix_det d[PIX_MAXDET];
    pix_compute_stats(&im, &s);
    int n = pix_find(&im, tol, d, PIX_MAXDET);
    printf("%s %dx%d negro %.3f plano %.3f dominante %d,%d,%d media %.0f,%.0f,%.0f patrones %d\n", path, w, h, s.black, s.gray_flat,
           s.dom_rgb[0], s.dom_rgb[1], s.dom_rgb[2], s.mean[0], s.mean[1], s.mean[2], n);
    for (int i = 0; i < n; i++)
        printf("  patrón %d en %d,%d-%d,%d código %04x %s celdas %d/%d peor %d sd %.1f\n", i, d[i].x0, d[i].y0, d[i].x1, d[i].y1,
               d[i].code, d[i].code_ok ? "ok" : "MEZCLADO", d[i].cells_ok, PIX_PAL, d[i].worst, d[i].worst_sd);
    free(px);
    return 0;
}

static int cmd_compare(const char *a, const char *b, int tol)
{
    int aw, ah, bw, bh; uint8_t *pa = load(a, &aw, &ah), *pb = load(b, &bw, &bh);
    if (!pa || !pb) { printf("no se puede leer\n"); return 2; }
    pix_img ia = { aw, ah, pa }, ib = { bw, bh, pb }; double m = 0, f = pix_diff(&ia, &ib, tol, &m);
    if (f < 0) printf("tamaño distinto %dx%d %dx%d\n", aw, ah, bw, bh); else printf("distintos %.4f media %.2f\n", f, m);
    free(pa); free(pb);
    return f < 0 ? 3 : 0;
}

static int cmd_series(int argc, char **argv)
{
    const char *mode = argv[2], *dir = argv[3], *comp = "MTL", *fila = "pixeles", *labels = NULL, *gold = NULL;
    int panels = 1, expected = -1, tol = 32;
    for (int i = 4; i + 1 < argc; i += 2) {
        if (!strcmp(argv[i], "--paneles")) panels = atoi(argv[i + 1]);
        else if (!strcmp(argv[i], "--esperado")) expected = (int)strtol(argv[i + 1], NULL, 16);
        else if (!strcmp(argv[i], "--comp")) comp = argv[i + 1];
        else if (!strcmp(argv[i], "--fila")) fila = argv[i + 1];
        else if (!strcmp(argv[i], "--etiquetas")) labels = argv[i + 1];
        else if (!strcmp(argv[i], "--oro")) gold = argv[i + 1];
        else if (!strcmp(argv[i], "--tol")) tol = atoi(argv[i + 1]);
        else if (!strcmp(argv[i], "--video")) {   /* paneles de vídeo, p. ej. 3 o 0,1 */
            for (char *s = argv[i + 1]; *s; ) { pix_eval_video_mask |= 1u << (strtol(s, &s, 10) & 31); if (*s == ',') s++; else break; }
        }
    }
    /* captura de pantalla completa (como Mayús+Cmd+3): ventana.txt dice dónde estaba la ventana */
    read_window([[@(dir) stringByAppendingPathComponent:@"ventana.txt"] fileSystemRepresentation]);
    NSArray *all = [[[NSFileManager defaultManager] contentsOfDirectoryAtPath:@(dir) error:nil] sortedArrayUsingSelector:@selector(compare:)];
    NSMutableArray *files = [NSMutableArray array];
    for (NSString *f in all) if ([f hasPrefix:@"f"] && [f hasSuffix:@".png"]) [files addObject:[@(dir) stringByAppendingPathComponent:f]];
    int nf = (int)files.count;
    if (!nf) { printf("CHECK SKIP %s %s — sin capturas en %s (falta el permiso de Grabación de pantalla de quien lo lanza)\n", comp, fila, dir); return 1; }
    pix_frame *fr = calloc(nf, sizeof *fr); uint8_t *prev = NULL; int pw = 0, ph = 0;
    for (int i = 0; i < nf; i++) {
        int w, h; uint8_t *px = load([files[i] fileSystemRepresentation], &w, &h);
        fr[i].diff_prev = -1;
        if (!px) continue;
        pix_img im = { w, h, px }; fr[i].w = w; fr[i].h = h;
        pix_compute_stats(&im, &fr[i].st);
        fr[i].n = pix_find(&im, tol, fr[i].d, PIX_MAXDET);
        if (prev && pw == w && ph == h) { pix_img pi = { pw, ph, prev }; fr[i].diff_prev = pix_diff(&pi, &im, 24, NULL); }
        free(prev); prev = px; pw = w; ph = h;
    }
    pix_result r[PIX_MAXDET]; int n = pix_eval(mode, fr, nf, panels, expected, r, PIX_MAXDET), fail = 0;
    NSArray *lab = labels ? [@(labels) componentsSeparatedByString:@","] : nil;
    for (int k = 0; k < n; k++) {
        NSString *tag = (lab && k < (int)lab.count) ? lab[k] : [NSString stringWithFormat:@"%d", k];
        NSArray *parts = [tag componentsSeparatedByString:@":"];   /* etiqueta[:componente] */
        const char *c = parts.count > 1 ? [parts[1] UTF8String] : comp;
        printf("CHECK %s %s %s%s%s — %s\n", r[k].verdict, c, fila, n > 1 || lab ? "-" : "", n > 1 || lab ? [parts[0] UTF8String] : "", r[k].detail);
        if (strcmp(r[k].verdict, "PASS")) fail = 1;
    }
    g_crop = 0;   /* la referencia ya está recortada */
    if (gold && prev) {
        int gw, gh; uint8_t *g = load(gold, &gw, &gh);
        if (!g) printf("CHECK SKIP %s %s-oro — sin imagen de referencia (apps_pixeles.sh bendecir la guarda)\n", comp, fila);
        else {
            pix_img gi = { gw, gh, g }, li = { pw, ph, prev }; double m = 0, f = pix_diff(&gi, &li, 24, &m);
            if (f < 0) printf("CHECK SKIP %s %s-oro — tamaño distinto (%dx%d frente a %dx%d)\n", comp, fila, pw, ph, gw, gh);
            else { printf("CHECK %s %s %s-oro — distintos %.4f media %.2f\n", f <= 0.02 ? "PASS" : "FAIL", comp, fila, f, m); if (f > 0.02) fail = 1; }
            free(g);
        }
    }
    free(prev); free(fr);
    return fail;
}

int main(int argc, char **argv)
{
    @autoreleasepool {
        int tol = 32;
        for (int i = 1; i + 1 < argc; i++) if (!strcmp(argv[i], "--tol")) tol = atoi(argv[i + 1]);
        for (int i = 1; i + 1 < argc; i++) if (!strcmp(argv[i], "--ventana")) read_window(argv[i + 1]);   /* analiza / compara */
        if (argc >= 5 && !strcmp(argv[1], "recorta")) return cmd_crop(argv[2], argv[3], argv[4]);
        if (argc >= 3 && !strcmp(argv[1], "ventana")) return cmd_window(argv[2]);
        if (argc >= 3 && !strcmp(argv[1], "analiza")) return cmd_analyze(argv[2], tol);
        if (argc >= 4 && !strcmp(argv[1], "compara")) return cmd_compare(argv[2], argv[3], tol);
        if (argc >= 4 && !strcmp(argv[1], "serie")) return cmd_series(argc, argv);
        fprintf(stderr, "uso: nvgpix ventana NOMBRE | analiza IMG | compara A B | serie MODO DIR [opciones]\n");
        return 2;
    }
}
