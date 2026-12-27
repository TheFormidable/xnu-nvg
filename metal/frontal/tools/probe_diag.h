/* SPDX-License-Identifier: GPL-3.0-only
 * probe_diag.h: what a probe prints when it reads wrong data (tools/prueba/llena.sh keeps the output): the first 8 wrong
 * texels, whether the texture is in video memory, and the same texture read again without drawing, now and 1 s later
 * (right on the second read = ordering or a wait; still wrong = the contents). */
#import <Metal/Metal.h>
#include <unistd.h>
#include <stdlib.h>

/* texels of bpt bytes that differ from want by more than tol in some byte; the first 8 are printed when name is given */
static unsigned long diag_texels(NSString *name, const void *got, const void *want, NSUInteger n, NSUInteger width, NSUInteger bpt, int tol)
{
    const uint8_t *g = got, *w = want;
    unsigned long bad = 0;
    for (NSUInteger i = 0; i < n; i++) {
        NSUInteger b = 0;
        while (b < bpt && abs((int)g[i * bpt + b] - (int)w[i * bpt + b]) <= tol) b++;
        if (b == bpt) continue;
        if (name && bad < 8) {
            printf("  mal %s x=%lu y=%lu esperado ", name.UTF8String, (unsigned long)(i % width), (unsigned long)(i / width));
            for (NSUInteger k = 0; k < bpt; k++) printf("%02x", w[i * bpt + k]);
            printf(" leido ");
            for (NSUInteger k = 0; k < bpt; k++) printf("%02x", g[i * bpt + k]);
            printf("\n");
        }
        bad++;
    }
    return bad;
}

/* the region of the texture again, by blit into a fresh buffer: want = w x h texels of bpt bytes */
static void diag_reread(NSString *name, id<MTLCommandQueue> q, id<MTLTexture> t, NSUInteger x, NSUInteger y, NSUInteger w, NSUInteger h,
                        NSUInteger bpt, const void *want, int tol)
{
    SEL in_vram = NSSelectorFromString(@"nvgInVideoMemory");
    const char *where = ![t respondsToSelector:in_vram] ? "sin dato (NVGMetal anterior: ver las lineas SPILLED)"
                      : ((BOOL (*)(id, SEL))[(NSObject *)t methodForSelector:in_vram])(t, in_vram) ? "video" : "sistema (SPILLED)";
    printf("  %s: textura %lux%lu, %lu bytes, en memoria: %s\n", name.UTF8String, (unsigned long)t.width, (unsigned long)t.height,
           (unsigned long)t.allocatedSize, where);
    for (int k = 0; k < 2; k++) {
        if (k) sleep(1);
        id<MTLBuffer> b = [q.device newBufferWithLength:w * h * bpt options:MTLResourceStorageModeShared];
        id<MTLCommandBuffer> cb = [q commandBuffer];
        id<MTLBlitCommandEncoder> be = [cb blitCommandEncoder];
        [be copyFromTexture:t sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(x, y, 0) sourceSize:MTLSizeMake(w, h, 1)
                   toBuffer:b destinationOffset:0 destinationBytesPerRow:w * bpt destinationBytesPerImage:w * h * bpt];
        [be endEncoding];
        [cb commit];
        [cb waitUntilCompleted];
        if (!b || cb.status != MTLCommandBufferStatusCompleted) { printf("  relectura %s: no se pudo (status %ld)\n", name.UTF8String, (long)cb.status); return; }
        printf("  relectura %s %s: %lu texels mal de %lu\n", name.UTF8String, k ? "1 s despues" : "al momento",
               diag_texels(nil, b.contents, want, w * h, w, bpt, tol), (unsigned long)(w * h));
    }
}
