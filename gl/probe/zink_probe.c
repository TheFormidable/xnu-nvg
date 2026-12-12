/* SPDX-License-Identifier: Apache-2.0
 * NVGGL GL1b: the first GPU work through Zink on NVIDIA's proprietary Vulkan driver (gl/docs/00-diseno-gl-zink.md).
 *
 * The simplest frontend there is: Zink's own gallium pipe_screen, driven directly (no GL state tracker yet, no window,
 * no winsys). Zink opens @rpath/libvulkan.1.dylib, which is gl/vkloader on the process's NGI runtime, so every Vulkan
 * call below goes to the driver; nothing is emulated and every result is read back and checked on the CPU.
 *   step 1  screen: Zink's Vulkan instance and device on the driver; names printed as the driver reports them
 *   step 2  clear:  clear_texture of an RGBA8 64x64 texture, read back, every pixel checked
 *   step 3  copy:   resource_copy_region into a second texture, read back, every pixel checked
 *   step 4  shader: a NIR compute shader (Zink -> SPIR-V -> NVIDIA's own compiler) writes 3*i+7 into an SSBO of 4096
 *                   words, read back, every word checked
 * Prints "ZINK_PROBE PASS" only when all four pass; any failure prints the step and stops. Exit 0 / 1. */
#include "pipe/p_context.h"
#include "pipe/p_defines.h"
#include "pipe/p_screen.h"
#include "pipe/p_state.h"
#include "util/u_inlines.h"
#include "util/os_time.h"
#include "compiler/nir/nir_builder.h"
#include "compiler/glsl_types.h"
#include "zink_public.h"
#include <stdio.h>
#include <string.h>

#define W 64
#define H 64
#define N 4096
static int fail(const char *step, const char *why) { printf("ZINK_PROBE FAIL %s: %s\n", step, why); return 1; }

static struct pipe_resource *tex(struct pipe_screen *s) {
    struct pipe_resource t;
    memset(&t, 0, sizeof t);
    t.target = PIPE_TEXTURE_2D; t.format = PIPE_FORMAT_R8G8B8A8_UNORM; t.width0 = W; t.height0 = H; t.depth0 = 1;
    t.array_size = 1; t.bind = PIPE_BIND_RENDER_TARGET | PIPE_BIND_SAMPLER_VIEW; t.usage = PIPE_USAGE_DEFAULT;
    return s->resource_create(s, &t);
}

static int check_tex(struct pipe_context *p, struct pipe_resource *r, uint32_t want, const char *step) {
    struct pipe_transfer *x = NULL;
    const uint8_t *m = pipe_texture_map(p, r, 0, 0, PIPE_MAP_READ, 0, 0, W, H, &x);
    if (!m) return fail(step, "texture_map READ returned NULL");
    int bad = 0;
    for (int y = 0; y < H; y++)
        for (int i = 0; i < W; i++) { uint32_t v; memcpy(&v, m + y * x->stride + i * 4, 4); bad += v != want; }
    pipe_texture_unmap(p, x);
    if (bad) { char w[64]; snprintf(w, sizeof w, "%d of %d pixels differ from 0x%08x", bad, W * H, want); return fail(step, w); }
    printf("ZINK_PROBE %s PASS %d/%d pixels 0x%08x\n", step, W * H, W * H, want);
    return 0;
}

int main(void) {
    setvbuf(stdout, NULL, _IOLBF, 0);   /* to a file or a pipe: keep the PASS lines if a later step crashes */
    glsl_type_singleton_init_or_ref();
    struct pipe_screen *s = zink_create_screen(NULL, NULL);
    if (!s) return fail("screen", "zink_create_screen returned NULL (see the ZINK/NVGGL lines above)");
    printf("ZINK_PROBE screen PASS name=\"%s\" vendor=\"%s\" device_vendor=\"%s\"\n", s->get_name(s), s->get_vendor(s),
           s->get_device_vendor ? s->get_device_vendor(s) : "?");
    struct pipe_context *p = s->context_create(s, NULL, 0);
    if (!p) return fail("context", "context_create returned NULL");

    /* step 2: clear */
    struct pipe_resource *a = tex(s), *b = tex(s);
    if (!a || !b) return fail("clear", "resource_create returned NULL");
    struct pipe_box box; u_box_3d(0, 0, 0, W, H, 1, &box);
    const uint8_t packed[4] = { 0xff, 0x00, 0x80, 0xff };   /* RGBA8 bytes; read back as little-endian 0xff8000ff */
    p->clear_texture(p, a, 0, &box, packed);
    if (check_tex(p, a, 0xff8000ffu, "clear")) return 1;

    /* step 3: copy */
    p->resource_copy_region(p, b, 0, 0, 0, 0, a, 0, &box);
    if (check_tex(p, b, 0xff8000ffu, "copy")) return 1;

    /* step 4: a compute shader through NIR -> SPIR-V -> the driver's compiler */
    const nir_shader_compiler_options *o = s->nir_options[MESA_SHADER_COMPUTE];
    nir_builder nb = nir_builder_init_simple_shader(MESA_SHADER_COMPUTE, o, "nvggl_probe");
    nb.shader->info.workgroup_size[0] = 64; nb.shader->info.workgroup_size[1] = 1; nb.shader->info.workgroup_size[2] = 1;
    nb.shader->info.num_ssbos = 1;
    nir_def *x = nir_channel(&nb, nir_load_global_invocation_id(&nb, 32), 0);
    nir_store_ssbo(&nb, nir_iadd_imm(&nb, nir_imul_imm(&nb, x, 3), 7), nir_imm_int(&nb, 0), nir_imul_imm(&nb, x, 4),
                   .write_mask = 0x1, .align_mul = 4);
    struct pipe_compute_state cs; memset(&cs, 0, sizeof cs);
    cs.ir_type = PIPE_SHADER_IR_NIR; cs.prog = nb.shader;
    void *cso = p->create_compute_state(p, &cs);
    if (!cso) return fail("shader", "create_compute_state returned NULL");
    struct pipe_resource *buf = pipe_buffer_create(s, PIPE_BIND_SHADER_BUFFER, PIPE_USAGE_DEFAULT, N * 4);
    if (!buf) return fail("shader", "pipe_buffer_create returned NULL");
    struct pipe_shader_buffer sb = { .buffer = buf, .buffer_offset = 0, .buffer_size = N * 4 };
    p->bind_compute_state(p, cso);
    p->set_shader_buffers(p, MESA_SHADER_COMPUTE, 0, 1, &sb, 0x1);
    struct pipe_grid_info g; memset(&g, 0, sizeof g);
    g.block[0] = 64; g.block[1] = 1; g.block[2] = 1; g.grid[0] = N / 64; g.grid[1] = 1; g.grid[2] = 1;
    p->launch_grid(p, &g);
    p->memory_barrier(p, PIPE_BARRIER_MAPPED_BUFFER);
    struct pipe_fence_handle *f = NULL;
    p->flush(p, &f, 0);
    if (!f || !s->fence_finish(s, NULL, f, OS_TIMEOUT_INFINITE)) return fail("shader", "the flush fence did not signal");
    s->fence_reference(s, &f, NULL);
    struct pipe_transfer *t = NULL;
    const uint32_t *w = pipe_buffer_map(p, buf, PIPE_MAP_READ, &t);
    if (!w) return fail("shader", "buffer_map READ returned NULL");
    int bad = 0;
    for (uint32_t i = 0; i < N; i++) bad += w[i] != 3 * i + 7;
    pipe_buffer_unmap(p, t);
    if (bad) { char why[64]; snprintf(why, sizeof why, "%d of %d words differ from 3*i+7", bad, N); return fail("shader", why); }
    printf("ZINK_PROBE shader PASS %d/%d words\n", N, N);

    p->delete_compute_state(p, cso);
    pipe_resource_reference(&buf, NULL); pipe_resource_reference(&a, NULL); pipe_resource_reference(&b, NULL);
    p->destroy(p);
    s->destroy(s);
    glsl_type_singleton_decref();
    printf("ZINK_PROBE PASS\n");
    return 0;
}
