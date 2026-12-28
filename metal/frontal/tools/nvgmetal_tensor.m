/* SPDX-License-Identifier: GPL-3.0-only */
/* GPU probe of NVGMetal's Metal 4 tensors (docs/METAL4.md), macOS 26: element access, matmul2d (one thread, a simdgroup,
 * transposed and accumulating) and an inline tensor, each checked against the CPU. Half precision shared by whole
 * simdgroups runs on the tensor cores: several tiles, accumulation into float, a size that is not whole tiles (the
 * loops), and the time of a 256x256x256 product against the same one with A transposed (the loops). Usage:
 *   nvgmetal_tensor [NVGMetal.bundle]   (none: the installed device) */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
#include <math.h>
#include <stdlib.h>
#if !defined(__arm64__)
typedef _Float16 float16_t;   /* the SDK names it on ARM only */
#endif

static int passed, total;
static void check(const char *name, BOOL ok)
{
    total++; passed += ok;
    printf("section %s %s\n", name, ok ? "PASS" : "FAIL");
    fflush(stdout);
}

static NSString *const source =
    @"#include <metal_stdlib>\n"
    "#include <metal_tensor>\n"
    "#include <MetalPerformancePrimitives/MetalPerformancePrimitives.h>\n"
    "using namespace metal;\n"
    "using namespace mpp::tensor_ops;\n"
    "typedef tensor<device float, dextents<int, 2>> tf;\n"
    "typedef tensor<device half, dextents<int, 2>> th;\n"
    "kernel void elem(tf a [[buffer(0)]], tf b [[buffer(1)]], device int *e [[buffer(2)]], uint2 p [[thread_position_in_grid]]) {\n"
    "  e[0] = a.get_extent(0); e[1] = a.get_extent(1); b[p.x, p.y] = a[p.x, p.y] * 2.0f; }\n"
    "kernel void mm(tf a [[buffer(0)]], tf b [[buffer(1)]], tf c [[buffer(2)]]) {\n"
    "  constexpr auto d = matmul2d_descriptor(16, 16, 16);\n"
    "  matmul2d<d, execution_thread> op; op.run(a, b, c); }\n"
    "kernel void mm_group(th a [[buffer(0)]], th b [[buffer(1)]], th c [[buffer(2)]]) {\n"
    "  constexpr auto d = matmul2d_descriptor(16, 16, 16);\n"
    "  matmul2d<d, execution_simdgroup> op; op.run(a, b, c); }\n"
    "kernel void mm_tt(tf a [[buffer(0)]], tf b [[buffer(1)]], tf c [[buffer(2)]]) {\n"
    "  constexpr auto d = matmul2d_descriptor(16, 16, 16, true, true, false, matmul2d_descriptor::mode::multiply_accumulate);\n"
    "  matmul2d<d, execution_thread> op; op.run(a, b, c); }\n"
    "kernel void tiles(th a [[buffer(0)]], th b [[buffer(1)]], th c [[buffer(2)]]) {\n"
    "  constexpr auto d = matmul2d_descriptor(48, 32, 64);\n"
    "  matmul2d<d, execution_simdgroups<4>> op; op.run(a, b, c); }\n"
    "kernel void tiles_acc(th a [[buffer(0)]], th b [[buffer(1)]], tf c [[buffer(2)]]) {\n"
    "  constexpr auto d = matmul2d_descriptor(48, 32, 64, false, false, false, matmul2d_descriptor::mode::multiply_accumulate);\n"
    "  matmul2d<d, execution_simdgroups<4>> op; op.run(a, b, c); }\n"
    "kernel void edge(th a [[buffer(0)]], th b [[buffer(1)]], th c [[buffer(2)]]) {\n"
    "  constexpr auto d = matmul2d_descriptor(16, 24, 16);\n"
    "  matmul2d<d, execution_simdgroup> op; op.run(a, b, c); }\n"
    "kernel void big(th a [[buffer(0)]], th b [[buffer(1)]], th c [[buffer(2)]]) {\n"
    "  constexpr auto d = matmul2d_descriptor(256, 256, 256);\n"
    "  matmul2d<d, execution_simdgroups<4>> op; op.run(a, b, c); }\n"
    "kernel void big_t(th a [[buffer(0)]], th b [[buffer(1)]], th c [[buffer(2)]]) {\n"
    "  constexpr auto d = matmul2d_descriptor(256, 256, 256, true, false);\n"
    "  matmul2d<d, execution_simdgroups<4>> op; op.run(a, b, c); }\n"
    "kernel void inl(device float *o [[buffer(0)]], uint i [[thread_position_in_grid]]) {\n"
    "  float m[16]; for (int k = 0; k < 16; k++) m[k] = float(k + i);\n"
    "  tensor<thread float, dextents<int, 2>, tensor_inline> t(m, dextents<int, 2>(4, 4));\n"
    "  o[i] = t[int(i & 3), 1] + float(t.get_extent(0)); }\n";

/* a rank 2 tensor over a buffer: `columns` of dimension 0, `rows` of dimension 1, packed */
static id<MTLTensor> over(id<MTLBuffer> b, MTLTensorDataType type, NSInteger columns, NSInteger rows)
{
    MTLTensorDescriptor *d = [MTLTensorDescriptor new];
    const NSInteger dims[2] = { columns, rows }, strides[2] = { 1, columns };
    d.dimensions = [[MTLTensorExtents alloc] initWithRank:2 values:dims];
    d.strides = [[MTLTensorExtents alloc] initWithRank:2 values:strides];
    d.dataType = type;
    d.usage = MTLTensorUsageCompute;
    d.storageMode = MTLStorageModeShared;
    NSError *e = nil;
    id<MTLTensor> t = [b newTensorWithDescriptor:d offset:0 error:&e];
    if (!t) printf("tensor: %s\n", e.localizedDescription.UTF8String);
    return t;
}

/* row r, column c of the operands of the tiled products: small integers, every product and sum exact in half */
static int av(int r, int c) { return (r * 7 + c * 3) % 5 - 1; }
static int bv(int r, int c) { return (r * 5 + c) % 7 - 2; }

/* a packed rows x columns half matrix */
static id<MTLBuffer> halves(id<MTLDevice> dev, int rows, int columns, int (^v)(int, int))
{
    id<MTLBuffer> b = [dev newBufferWithLength:(NSUInteger)rows * columns * 2 options:MTLResourceStorageModeShared];
    float16_t *p = b.contents;
    for (int r = 0; r < rows; r++)
        for (int c = 0; c < columns; c++) p[r * columns + c] = v ? v(r, c) : 0;
    return b;
}

static int product(int r, int c, int k)
{
    int s = 0;
    for (int j = 0; j < k; j++) s += av(r, j) * bv(j, c);
    return s;
}

int main(int argc, char **argv)
{
    setenv("NVG_METAL4", "1", 1);
    @autoreleasepool {
        id<MTLDevice> dev = nil;
        if (argc > 1) {
            /* a device of the given bundle's own class: MTLCreateSystemDefaultDevice would give the installed one */
            NSBundle *bundle = [NSBundle bundleWithPath:@(argv[1])];
            Class c = [bundle load] ? bundle.principalClass : Nil;
            if (!c) { printf("NVGMETAL_TENSOR FAIL: the bundle did not load\n"); return 1; }
            io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
            dev = [[c alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc];
            IOObjectRelease(svc);
        } else {
            dev = MTLCreateSystemDefaultDevice();
        }
        if (!dev) { printf("NVGMETAL_TENSOR FAIL: no device\n"); return 1; }
        printf("tensor probe: %s\n", argc > 1 ? argv[1] : "installed device");
        NSError *e = nil;
        id<MTL4CommandQueue> q = [dev newMTL4CommandQueue];
        id<MTL4CommandBuffer> cb = [dev newCommandBuffer];
        id<MTL4CommandAllocator> alloc = [dev newCommandAllocator];
        id<MTL4Compiler> comp = [dev newCompilerWithDescriptor:[MTL4CompilerDescriptor new] error:&e];
        MTL4LibraryDescriptor *ld = [MTL4LibraryDescriptor new];
        ld.source = source;
        ld.options = [MTLCompileOptions new];
        ld.options.languageVersion = MTLLanguageVersion4_0;
        id<MTLLibrary> lib = [comp newLibraryWithDescriptor:ld error:&e];
        NSMutableDictionary<NSString *, id<MTLComputePipelineState>> *ps = [NSMutableDictionary new];
        for (NSString *name in @[ @"elem", @"mm", @"mm_group", @"mm_tt", @"inl", @"tiles", @"tiles_acc", @"edge", @"big", @"big_t" ]) {
            MTL4LibraryFunctionDescriptor *f = [MTL4LibraryFunctionDescriptor new];
            f.library = lib;
            f.name = name;
            MTL4ComputePipelineDescriptor *cd = [MTL4ComputePipelineDescriptor new];
            cd.computeFunctionDescriptor = f;
            ps[name] = [comp newComputePipelineStateWithDescriptor:cd compilerTaskOptions:nil error:&e];
            if (!ps[name]) printf("%s: %s\n", name.UTF8String, e.localizedDescription.UTF8String);
        }
        check("pipelines", q && ps.count == 10);
        if (!q || ps.count != 10) return 1;

        /* A = 16x16 (M x K), B = 16x16 (K x N); Apple takes K, and M or N, in multiples of 16, row by row */
        float ref[256] = { 0 }, A[256], B[256];
        for (int i = 0; i < 256; i++) { A[i] = (i % 5) - 1; B[i] = (i % 7) - 2; }
        for (int r = 0; r < 16; r++)
            for (int c = 0; c < 16; c++)
                for (int k = 0; k < 16; k++) ref[r * 16 + c] += A[r * 16 + k] * B[k * 16 + c];

        const MTLResourceOptions shared = MTLResourceStorageModeShared;
        id<MTLBuffer> a = [dev newBufferWithBytes:A length:sizeof A options:shared], b = [dev newBufferWithBytes:B length:sizeof B options:shared];
        id<MTLBuffer> c = [dev newBufferWithLength:sizeof A options:shared], x = [dev newBufferWithLength:sizeof A options:shared];
        float16_t Ah[256], Bh[256];
        float At[256], Bt[256];
        for (int r = 0; r < 16; r++)
            for (int k = 0; k < 16; k++) {
                Ah[r * 16 + k] = A[r * 16 + k]; Bh[r * 16 + k] = B[r * 16 + k];
                At[k * 16 + r] = A[r * 16 + k]; Bt[k * 16 + r] = B[r * 16 + k];   /* the transposed operands' storage */
            }
        id<MTLBuffer> ah = [dev newBufferWithBytes:Ah length:sizeof Ah options:shared], bh = [dev newBufferWithBytes:Bh length:sizeof Bh options:shared];
        id<MTLBuffer> ch = [dev newBufferWithLength:sizeof Ah options:shared];
        id<MTLBuffer> at = [dev newBufferWithBytes:At length:sizeof At options:shared], bt = [dev newBufferWithBytes:Bt length:sizeof Bt options:shared];

        MTL4ArgumentTableDescriptor *td = [MTL4ArgumentTableDescriptor new];
        td.maxBufferBindCount = 3;
        id<MTLSharedEvent> done = [dev newSharedEvent];
        __block uint64_t value = 0;
        BOOL (^run)(NSString *, NSArray *, MTLSize, MTLSize) = ^BOOL(NSString *name, NSArray *args, MTLSize grid, MTLSize group) {
            NSError *te = nil;
            id<MTL4ArgumentTable> table = [dev newArgumentTableWithDescriptor:td error:&te];
            for (NSUInteger i = 0; i < args.count; i++) {
                id o = args[i];
                if ([o conformsToProtocol:@protocol(MTLTensor)]) [table setResource:((id<MTLTensor>)o).gpuResourceID atBufferIndex:i];
                else [table setAddress:((id<MTLBuffer>)o).gpuAddress atIndex:i];
            }
            [cb beginCommandBufferWithAllocator:alloc];
            id<MTL4ComputeCommandEncoder> ce = [cb computeCommandEncoder];
            [ce setComputePipelineState:ps[name]];
            [ce setArgumentTable:table];
            [ce dispatchThreads:grid threadsPerThreadgroup:group];
            [ce endEncoding];
            [cb endCommandBuffer];
            [q commit:(id<MTL4CommandBuffer>[]){ cb } count:1];
            [q signalEvent:done value:++value];
            return [done waitUntilSignaledValue:value timeoutMS:5000];
        };
        const MTLSize one = MTLSizeMake(1, 1, 1);

        id<MTLBuffer> ext = [dev newBufferWithLength:8 options:shared];
        BOOL ok = run(@"elem", @[ over(a, MTLTensorDataTypeFloat32, 16, 16), over(x, MTLTensorDataTypeFloat32, 16, 16), ext ],
                      MTLSizeMake(16, 16, 1), MTLSizeMake(16, 1, 1));
        const float *px = x.contents;
        const int *pe = ext.contents;
        for (int i = 0; i < 256; i++) ok = ok && px[i] == 2 * A[i];
        check("elements", ok && pe[0] == 16 && pe[1] == 16);

        const float *pc = c.contents;
        ok = run(@"mm", @[ over(a, MTLTensorDataTypeFloat32, 16, 16), over(b, MTLTensorDataTypeFloat32, 16, 16),
                           over(c, MTLTensorDataTypeFloat32, 16, 16) ], one, one);
        for (int i = 0; i < 256; i++) ok = ok && pc[i] == ref[i];
        check("matmul", ok);

        /* c already holds the product: accumulating gives twice it */
        ok = run(@"mm_tt", @[ over(at, MTLTensorDataTypeFloat32, 16, 16), over(bt, MTLTensorDataTypeFloat32, 16, 16),
                              over(c, MTLTensorDataTypeFloat32, 16, 16) ], one, one);
        for (int i = 0; i < 256; i++) ok = ok && pc[i] == 2 * ref[i];
        check("matmul-transposed-accumulate", ok);

        ok = run(@"mm_group", @[ over(ah, MTLTensorDataTypeFloat16, 16, 16), over(bh, MTLTensorDataTypeFloat16, 16, 16),
                                 over(ch, MTLTensorDataTypeFloat16, 16, 16) ], MTLSizeMake(32, 1, 1), MTLSizeMake(32, 1, 1));
        const float16_t *ph = ch.contents;
        for (int i = 0; i < 256; i++) ok = ok && ph[i] == (float16_t)ref[i];
        check("matmul-simdgroup-half", ok);

        ok = run(@"inl", @[ x ], MTLSizeMake(16, 1, 1), MTLSizeMake(16, 1, 1));
        for (int i = 0; i < 16; i++) ok = ok && px[i] == (float)(4 + (i & 3) + i + 4);
        check("inline", ok);
        const MTLSize warps = MTLSizeMake(128, 1, 1);
        const MTLTensorDataType h = MTLTensorDataTypeFloat16;
        /* A = 48x64, B = 64x32, C = 48x32: six tiles over four simdgroups */
        id<MTLBuffer> ta = halves(dev, 48, 64, ^(int r, int col) { return av(r, col); });
        id<MTLBuffer> tb = halves(dev, 64, 32, ^(int r, int col) { return bv(r, col); });
        id<MTLBuffer> tc = halves(dev, 48, 32, nil);
        ok = run(@"tiles", @[ over(ta, h, 64, 48), over(tb, h, 32, 64), over(tc, h, 32, 48) ], warps, warps);
        const float16_t *pt = tc.contents;
        for (int r = 0; r < 48; r++)
            for (int col = 0; col < 32; col++) ok = ok && pt[r * 32 + col] == product(r, col, 64);
        check("tensor-cores-tiles", ok);

        id<MTLBuffer> fc = [dev newBufferWithLength:48 * 32 * 4 options:shared];
        float *pf = fc.contents;
        for (int i = 0; i < 48 * 32; i++) pf[i] = i;
        ok = run(@"tiles_acc", @[ over(ta, h, 64, 48), over(tb, h, 32, 64), over(fc, MTLTensorDataTypeFloat32, 32, 48) ], warps, warps);
        for (int r = 0; r < 48; r++)
            for (int col = 0; col < 32; col++) ok = ok && pf[r * 32 + col] == r * 32 + col + product(r, col, 64);
        check("tensor-cores-accumulate-float", ok);

        /* 24 columns are not whole tiles */
        id<MTLBuffer> eb = halves(dev, 16, 24, ^(int r, int col) { return bv(r, col); });
        id<MTLBuffer> ec = halves(dev, 16, 24, nil);
        id<MTLBuffer> ea = halves(dev, 16, 16, ^(int r, int col) { return av(r, col); });
        ok = run(@"edge", @[ over(ea, h, 16, 16), over(eb, h, 24, 16), over(ec, h, 24, 16) ], MTLSizeMake(32, 1, 1), MTLSizeMake(32, 1, 1));
        const float16_t *pd = ec.contents;
        for (int r = 0; r < 16; r++)
            for (int col = 0; col < 24; col++) ok = ok && pd[r * 24 + col] == product(r, col, 16);
        check("edge-loops", ok);

        /* 0 and 1 keep every sum of 256 products exact in half; `at` stores A transposed */
        id<MTLBuffer> ga = halves(dev, 256, 256, ^(int r, int col) { return (r + col) % 3 == 0; });
        id<MTLBuffer> gt = halves(dev, 256, 256, ^(int r, int col) { return (col + r) % 3 == 0; });
        id<MTLBuffer> gb = halves(dev, 256, 256, ^(int r, int col) { return (r * 2 + col) % 5 == 0; });
        id<MTLBuffer> gc = halves(dev, 256, 256, nil), gd = halves(dev, 256, 256, nil);
        double ms[2] = { 0, 0 };
        ok = YES;
        for (int side = 0; side < 2; side++) {
            NSArray *args = @[ over(side ? gt : ga, h, 256, 256), over(gb, h, 256, 256), over(side ? gd : gc, h, 256, 256) ];
            ok = ok && run(side ? @"big_t" : @"big", args, warps, warps);   /* the first one also warms up */
            const CFAbsoluteTime from = CFAbsoluteTimeGetCurrent();
            for (int i = 0; i < 8 && ok; i++) ok = run(side ? @"big_t" : @"big", args, warps, warps);
            ms[side] = (CFAbsoluteTimeGetCurrent() - from) * 1000 / 8;
        }
        const float16_t *pg = gc.contents, *pl = gd.contents;
        for (int r = 0; r < 256 && ok; r++)
            for (int col = 0; col < 256; col++) {
                int sum = 0;
                for (int j = 0; j < 256; j++) sum += ((r + j) % 3 == 0) && ((j * 2 + col) % 5 == 0);
                ok = ok && pg[r * 256 + col] == sum && pl[r * 256 + col] == sum;
            }
        check("matmul-256", ok);
        printf("256x256x256 half: tensor cores %.2f ms, loops %.2f ms\n", ms[0], ms[1]);

        printf("NVGMETAL_TENSOR %s %d/%d\n", passed == total ? "PASS" : "FAIL", passed, total);
    }
    return passed == total ? 0 : 1;
}
