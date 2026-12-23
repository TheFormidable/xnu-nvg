// The soft VRAM gate (metal/core/nvg_vramgate.h) on the card: fill video memory with 64 MiB Private textures and buffers,
// then start a second process that draws. Never exhausts the card: it stops at FLOOR_MB free (a channel refused for want of
// memory leaks in NVIDIA's RM before reinicio22).
//   vramgate NVGMetal.bundle          gate as shipped: resources spill, the free figure stops falling, the child draws
//   NVG_VRAM_GATE=0 vramgate ...      without it: the free figure falls to FLOOR_MB (no child)
// VRAM_FREE_CMD: a shell command that prints the card's free video memory in MiB.
// clang -fobjc-arc vramgate.m -framework Foundation -framework Metal -framework IOKit -o vramgate
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
#include <sys/wait.h>

#define FLOOR_MB 350
#define PIECE_MB 64
#define PIECES_MAX 180   /* 11.25 GiB: more than the card */

static long free_mb(void)
{
    const char *c = getenv("VRAM_FREE_CMD");
    FILE *p = c ? popen(c, "r") : NULL;
    long v = -1;
    if (p) { if (fscanf(p, "%ld", &v) != 1) v = -1; pclose(p); }
    return v;
}
static id<MTLDevice> device(const char *path)
{
    NSBundle *b = [NSBundle bundleWithPath:@(path)];
    [b load];
    io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
    return [[b.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)s];
}
static int draws(id<MTLDevice> d)
{
    id<MTLCommandQueue> q = [d newCommandQueue];
    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:256 height:256 mipmapped:NO];
    td.storageMode = MTLStorageModePrivate; td.usage = MTLTextureUsageRenderTarget;
    id<MTLTexture> t = [d newTextureWithDescriptor:td];
    id<MTLBuffer> out = [d newBufferWithLength:256 * 4 * 256 options:MTLResourceStorageModeShared];
    if (!q || !t || !out) return 0;
    MTLRenderPassDescriptor *p = [MTLRenderPassDescriptor renderPassDescriptor];
    p.colorAttachments[0].texture = t; p.colorAttachments[0].loadAction = MTLLoadActionClear;
    p.colorAttachments[0].storeAction = MTLStoreActionStore; p.colorAttachments[0].clearColor = MTLClearColorMake(1, 0, 0, 1);
    id<MTLCommandBuffer> cb = [q commandBuffer];
    [[cb renderCommandEncoderWithDescriptor:p] endEncoding];
    id<MTLBlitCommandEncoder> be = [cb blitCommandEncoder];
    [be copyFromTexture:t sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(256, 256, 1)
               toBuffer:out destinationOffset:0 destinationBytesPerRow:1024 destinationBytesPerImage:262144];
    [be endEncoding];
    [cb commit]; [cb waitUntilCompleted];
    const uint8_t *px = out.contents;
    return !cb.error && px[0] == 255 && px[1] == 0 && px[262140] == 255;
}

int main(int argc, char **argv)
{
    @autoreleasepool {
        setvbuf(stdout, NULL, _IOLBF, 0);
        if (argc < 2) { fprintf(stderr, "usage: vramgate NVGMetal.bundle\n"); return 2; }
        if (argc > 2) {   /* the second process */
            const int ok = draws(device(argv[1]));
            printf("child: %s\n", ok ? "PASS draws" : "FAIL no GPU");
            return ok ? 0 : 1;
        }
        const char *gate_env = getenv("NVG_VRAM_GATE");
        const int gate = !gate_env || *gate_env != '0';
        id<MTLDevice> d = device(argv[1]);
        long fr = free_mb();
        if (!d || fr < 0) { printf("VRAMGATE FAIL setup (device %d, free %ld)\n", d != nil, fr); return 1; }
        printf("start: free %ld MiB, gate %s\n", fr, gate ? "on" : "off");
        NSMutableArray *held = [NSMutableArray array];
        int flat = 0, n = 0;
        while (n < PIECES_MAX) {
            if (fr < FLOOR_MB + PIECE_MB) break;
            if (n & 1) {
                id<MTLBuffer> b = [d newBufferWithLength:(NSUInteger)PIECE_MB << 20 options:MTLResourceStorageModePrivate];
                if (!b) { printf("piece %d: buffer nil\n", n); break; }
                [held addObject:b];
            } else {
                MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:4096 height:4096 mipmapped:NO];
                td.storageMode = MTLStorageModePrivate; td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
                id<MTLTexture> t = [d newTextureWithDescriptor:td];
                if (!t) { printf("piece %d: texture nil\n", n); break; }
                [held addObject:t];
            }
            n++;
            const long now = free_mb();
            if (now < 0) { printf("VRAMGATE FAIL free figure lost\n"); return 1; }
            flat = now >= fr - PIECE_MB / 4 ? flat + 1 : 0;
            fr = now;
            if (n % 10 == 0) printf("piece %d: free %ld MiB\n", n, fr);
            if (flat >= 20) break;   /* twenty pieces took no video memory: they are all spilling */
        }
        printf("end: %d pieces (%d MiB), free %ld MiB, %d in a row without video memory\n", n, n * PIECE_MB, fr, flat);
        if (!gate) { printf("VRAMGATE %s without the gate\n", fr < FLOOR_MB + 2 * PIECE_MB ? "filled the card to the floor" : "did not reach the floor"); return 0; }
        if (flat < 20 || fr < FLOOR_MB) { printf("VRAMGATE FAIL the card was not held back\n"); return 1; }
        pid_t c = fork();
        if (!c) { execl(argv[0], argv[0], argv[1], "child", (char *)NULL); _exit(3); }
        int st = 0;
        for (int i = 0; i < 600 && waitpid(c, &st, WNOHANG) == 0; i++) usleep(100000);
        const int child_ok = WIFEXITED(st) && WEXITSTATUS(st) == 0;
        const int self_ok = draws(d);
        printf("VRAMGATE %s (child %d, self %d, free %ld MiB)\n", child_ok && self_ok ? "PASS" : "FAIL", child_ok, self_ok, free_mb());
        return child_ok && self_ok ? 0 : 1;
    }
}
