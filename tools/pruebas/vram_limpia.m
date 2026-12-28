// SPDX-License-Identifier: GPL-3.0-only
// vram_limpia: does video memory reach a new Metal process with another process's data in it?
// "escribe" fills private buffers with a pattern and exits without clearing; "lee" allocates the same and counts it.
#import <Metal/Metal.h>
#include <stdio.h>
#include <string.h>

#define CHUNK (128u << 20)
#define CHUNKS 8
#define PAT 0x5ec2e75au

int main(int argc, char **argv)
{
    @autoreleasepool {
        BOOL writer = argc > 1 && !strcmp(argv[1], "escribe");
        id<MTLDevice> d = MTLCreateSystemDefaultDevice();
        if (!d) { puts("VRAM_LIMPIA FAIL sin dispositivo Metal"); return 2; }
        id<MTLCommandQueue> q = [d newCommandQueue];
        id<MTLBuffer> staging = [d newBufferWithLength:CHUNK options:MTLResourceStorageModeShared];
        NSMutableArray *keep = [NSMutableArray array];
        uint64_t found = 0, nonzero = 0;
        if (writer)
            for (uint32_t i = 0; i < CHUNK / 4; i++) ((uint32_t *)staging.contents)[i] = PAT;
        for (int c = 0; c < CHUNKS; c++) {
            id<MTLBuffer> v = [d newBufferWithLength:CHUNK options:MTLResourceStorageModePrivate];
            if (!staging || !v) { printf("VRAM_LIMPIA FAIL sin memoria en el bloque %d\n", c); return 2; }
            [keep addObject:v];
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLBlitCommandEncoder> b = [cb blitCommandEncoder];
            [b copyFromBuffer:writer ? staging : v sourceOffset:0 toBuffer:writer ? v : staging destinationOffset:0 size:CHUNK];
            [b endEncoding];
            [cb commit];
            [cb waitUntilCompleted];
            if (cb.status != MTLCommandBufferStatusCompleted) { puts("VRAM_LIMPIA FAIL la copia no terminó"); return 2; }
            const uint32_t *p = staging.contents;
            for (uint32_t i = 0; !writer && i < CHUNK / 4; i++) {
                found += p[i] == PAT;
                nonzero += p[i] != 0;
            }
        }
        if (writer) { puts("VRAM_LIMPIA escrito 1 GiB"); return 0; }
        printf("VRAM_LIMPIA %s palabras_del_otro_proceso=%llu no_cero=%llu\n", found ? "FAIL" : "PASS", found, nonzero);
        return found ? 1 : 0;
    }
}
