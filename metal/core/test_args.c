/* SPDX-License-Identifier: GPL-3.0-only */
#define _POSIX_C_SOURCE 200809L
/* Host test of nvg_args (package "argumentos") on a CPU Vulkan implementation (Mesa lavapipe through the Khronos
 * loader, the test's own choice). Covers: the argument encoder's layout and the reflection's, the bindless heap of
 * set 2 (indices, reuse after the GPU), an argument buffer read by a kernel through the heap (testdata/args_kernel.comp,
 * which reads exactly what an air2nvvm kernel reads), useResource hazards, indirect dispatch with air2nvvm's bit-31 push
 * words and a GPU-written indirect buffer, indirect draws (plain and indexed, baseInstance and vertexOffset checked
 * pixel by pixel), no-copy buffers over the test's own pages, and every refusal.
 * Without a Vulkan 1.3 device the device part says so and passes. */
#include "nvg_args.h"
#include "nvg_device_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>
#include "testdata/args_kernel_spv.h"
#include "testdata/args_draw_vert_spv.h"
#include "testdata/args_draw_frag_spv.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ==== pure: layouts, types, reflection ============================================================================== */
static const char reflect_json[] =
    "{\"status\":\"ok\",\"entry\":\"k\",\"stage\":\"kernel\",\"set\":0,\"local_size\":[4,2,1],\"buffer_mask\":3,"
    "\"shared_bytes\":0,\"own_shared_bytes\":0,\"max_total_threads_per_threadgroup\":256,\"uses\":{\"barrier\":false},"
    "\"resources\":[{\"kind\":\"table\",\"global\":\"nvmtl.table\",\"set\":0,\"binding\":640,\"slot\":0,\"bytes\":248,"
    "\"dim\":\"\",\"comp\":\"\",\"depth\":false,\"readonly\":false,\"words\":[0,0]}],"
    "\"arguments\":[{\"name\":\"args\",\"kind\":\"buffer\",\"index\":0,\"count\":1,\"access\":\"read\",\"type_name\":\"Args\","
    "\"address_space\":2,\"data_size\":56,\"alignment\":16,\"buffer_size\":0,\"indirect\":true,\"argbuf\":["
    "{\"name\":\"t\",\"id\":0,\"kind\":\"texture\",\"access\":\"read\",\"offset\":0,\"type_name\":\"texture2d<float, sample>\",\"count\":1,\"array\":false,\"size\":8},"
    "{\"name\":\"s\",\"id\":1,\"kind\":\"sampler\",\"access\":\"read\",\"offset\":8,\"type_name\":\"sampler\",\"count\":1,\"array\":false,\"size\":8},"
    "{\"name\":\"out\",\"id\":2,\"kind\":\"buffer\",\"access\":\"read_write\",\"offset\":16,\"type_name\":\"uint\",\"count\":1,\"array\":false,\"size\":8},"
    "{\"name\":\"many\",\"id\":3,\"kind\":\"texture\",\"access\":\"read\",\"offset\":24,\"type_name\":\"texture2d<float, sample>\",\"count\":1,\"array\":false,\"size\":16},"
    "{\"name\":\"pad\",\"id\":-1,\"kind\":\"data\",\"access\":\"read\",\"offset\":40,\"type_name\":\"uint\",\"count\":1,\"array\":false,\"size\":4},"
    "{\"name\":\"k\",\"id\":5,\"kind\":\"data\",\"access\":\"read\",\"offset\":48,\"type_name\":\"float2\",\"count\":1,\"array\":false,\"size\":8}]},"
    "{\"name\":\"o\",\"kind\":\"buffer\",\"index\":1,\"count\":1,\"access\":\"read_write\",\"type_name\":\"uint\",\"address_space\":1,"
    "\"data_size\":4,\"alignment\":4,\"buffer_size\":0,\"indirect\":false},"
    "{\"name\":\"tx\",\"kind\":\"texture\",\"index\":2,\"count\":1,\"access\":\"read\",\"type_name\":\"depthcube_array<float>\",\"address_space\":0,"
    "\"data_size\":0,\"alignment\":0,\"buffer_size\":0,\"indirect\":false}],"
    "\"air_intrinsics\":[],\"notes\":[\"a \\\"quoted\\\" note\\n\"]}";

static void pure_tests(void)
{
    char why[200];
    uint32_t al;
    CHECK(nvg_args_type_size(NVG_DT_FLOAT, &al) == 4 && al == 4);
    CHECK(nvg_args_type_size(NVG_DT_FLOAT + 2, &al) == 16 && al == 16);        /* float3 */
    CHECK(nvg_args_type_size(NVG_DT_HALF + 2, &al) == 8 && al == 8);           /* half3 */
    CHECK(nvg_args_type_size(NVG_DT_CHAR + 2, &al) == 4 && al == 4);           /* char3 */
    CHECK(nvg_args_type_size(15, &al) == 64 && al == 16);                      /* float4x4 */
    CHECK(nvg_args_type_size(11, &al) == 48 && al == 16);                      /* float3x3 */
    CHECK(nvg_args_type_size(10, &al) == 24 && al == 8);                       /* float3x2 */
    CHECK(nvg_args_type_size(20, &al) == 8 && al == 4);                        /* half2x2 */
    CHECK(nvg_args_type_size(NVG_DT_ULONG + 1, &al) == 16 && al == 16);        /* ulong2 */
    CHECK(nvg_args_type_size(NVG_DT_BOOL, &al) == 1 && al == 1);
    CHECK(nvg_args_type_size(NVG_DT_R8UNORM, &al) == 1 && nvg_args_type_size(73, &al) == 8);
    CHECK(nvg_args_type_size(NVG_DT_TEXTURE, &al) == 0 && nvg_args_type_size(NVG_DT_STRUCT, &al) == 0);

    /* the kernel's argument buffer, from descriptors given out of order */
    struct nvg_arg_desc a[5] = {
        { NVG_DT_POINTER, 2, 0, 1, 0, 0 }, { NVG_DT_TEXTURE, 0, 0, 0, 2, 0 }, { NVG_DT_FLOAT + 3, 4, 0, 0, 0, 0 },
        { NVG_DT_SAMPLER, 1, 0, 0, 0, 0 }, { NVG_DT_TEXTURE, 3, 0, 0, 2, 0 }
    };
    struct nvg_arg_layout *l = nvg_args_layout(a, 5, why, sizeof why);
    CHECK(l != NULL);
    if (l) {
        uint32_t off = 0;
        CHECK(l->length == 48 && l->alignment == 16 && l->count == 5);
        CHECK(nvg_args_find(l, 0, &off) && off == 0);
        CHECK(nvg_args_find(l, 1, &off) && off == 8);
        CHECK(nvg_args_find(l, 2, &off) && off == 16);
        CHECK(nvg_args_find(l, 3, &off) && off == 24);
        CHECK(nvg_args_find(l, 4, &off) && off == 32 && nvg_args_find(l, 4, NULL)->data_type == NVG_DT_FLOAT + 3);
        CHECK(nvg_args_find(l, 5, &off) == NULL);
        free(l);
    }
    /* arrays: textures [[id(4)]] x 8, then a uint at id 12, a float3 array at 13 x 2 (stride 16) */
    struct nvg_arg_desc b[3] = { { NVG_DT_TEXTURE, 4, 8, 0, 2, 0 }, { NVG_DT_UINT, 12, 0, 0, 0, 0 }, { NVG_DT_FLOAT + 2, 13, 2, 0, 0, 0 } };
    l = nvg_args_layout(b, 3, why, sizeof why);
    CHECK(l != NULL);
    if (l) {
        uint32_t off = 0;
        CHECK(nvg_args_find(l, 4, &off) && off == 0);
        CHECK(nvg_args_find(l, 11, &off) && off == 56);
        CHECK(nvg_args_find(l, 12, &off) && off == 64);
        CHECK(nvg_args_find(l, 13, &off) && off == 80);
        CHECK(nvg_args_find(l, 14, &off) && off == 96);
        CHECK(l->length == 112 && l->alignment == 16);
        free(l);
    }
    /* constantBlockAlignment raises a constant's alignment */
    struct nvg_arg_desc cba[2] = { { NVG_DT_UINT, 0, 0, 0, 0, 0 }, { NVG_DT_UINT, 1, 0, 0, 0, 64 } };
    l = nvg_args_layout(cba, 2, why, sizeof why);
    CHECK(l && nvg_args_find(l, 1, NULL)->offset == 64 && l->length == 128);
    free(l);
    /* refusals, each with a reason */
    struct nvg_arg_desc ov[2] = { { NVG_DT_TEXTURE, 0, 4, 0, 2, 0 }, { NVG_DT_SAMPLER, 2, 0, 0, 0, 0 } };
    CHECK(nvg_args_layout(ov, 2, why, sizeof why) == NULL && strstr(why, "overlap"));
    struct nvg_arg_desc st = { NVG_DT_STRUCT, 0, 0, 0, 0, 0 };
    CHECK(nvg_args_layout(&st, 1, why, sizeof why) == NULL && strstr(why, "struct"));
    struct nvg_arg_desc icb = { NVG_DT_INDIRECT_COMMAND_BUFFER, 0, 0, 0, 0, 0 };
    {   /* M12 phase 2: an ICB and a pipeline state are 64-bit handles (the records' address, the gpuResourceID) */
        struct nvg_arg_layout *l = nvg_args_layout(&icb, 1, why, sizeof why);
        CHECK(l && l->length == 8 && l->m[0].data_type == NVG_DT_POINTER);
        free(l);
    }
    struct nvg_arg_desc rp[2] = { { NVG_DT_RENDER_PIPELINE, 0, 0, 0, 0, 0 }, { NVG_DT_COMPUTE_PIPELINE, 1, 0, 0, 0, 0 } };
    {
        struct nvg_arg_layout *l = nvg_args_layout(rp, 2, why, sizeof why);
        CHECK(l && l->length == 16 && l->m[1].data_type == NVG_DT_POINTER);
        free(l);
    }
    struct nvg_arg_desc as = { NVG_DT_INSTANCE_ACCELERATION_STRUCTURE, 0, 0, 0, 0, 0 };
    {   /* M36: the structure's address, 8 bytes */
        struct nvg_arg_layout *l = nvg_args_layout(&as, 1, why, sizeof why);
        CHECK(l && l->length == 8 && l->m[0].data_type == NVG_DT_POINTER);
        free(l);
    }
    struct nvg_arg_desc vft = { NVG_DT_VISIBLE_FUNCTION_TABLE, 0, 0, 0, 0, 0 };   /* M5: the table's address, 8 bytes */
    struct nvg_arg_layout *vl = nvg_args_layout(&vft, 1, why, sizeof why);
    CHECK(vl && vl->length == 8 && nvg_args_find(vl, 0, NULL) && nvg_args_find(vl, 0, NULL)->data_type == NVG_DT_POINTER);
    free(vl);
    struct nvg_arg_desc ift = { NVG_DT_INTERSECTION_FUNCTION_TABLE, 0, 0, 0, 0, 0 };
    {   /* M36: the table's address, 8 bytes */
        struct nvg_arg_layout *l = nvg_args_layout(&ift, 1, why, sizeof why);
        CHECK(l && l->length == 8 && l->m[0].data_type == NVG_DT_POINTER);
        free(l);
    }
    struct nvg_arg_desc bad = { 57, 0, 0, 0, 0, 0 };
    CHECK(nvg_args_layout(&bad, 1, why, sizeof why) == NULL && strstr(why, "57"));
    CHECK(nvg_args_layout(a, 0, why, sizeof why) == NULL);
    struct nvg_arg_desc npot = { NVG_DT_UINT, 0, 0, 0, 0, 24 };
    CHECK(nvg_args_layout(&npot, 1, why, sizeof why) == NULL && strstr(why, "power of two"));

    uint8_t buf[16] = { 0 };
    nvg_args_put64(buf, 8, 0x1122334455667788ull);
    CHECK(buf[8] == 0x88 && buf[15] == 0x11 && buf[7] == 0);

    /* push words of an indirect dispatch: air2nvvm's bit 31 */
    uint32_t w[12], tg[3] = { 8, 4, 2 };
    nvg_args_indirect_push(tg, w);
    CHECK(w[0] == (0x80000000u | 8) && w[1] == (0x80000000u | 4) && w[2] == (0x80000000u | 2));
    CHECK(w[3] == 0 && w[5] == 0 && w[6] == 0 && w[8] == 0 && w[9] == 0x80000000u && w[11] == 0x80000000u);

    /* type names */
    CHECK(nvg_reflect_data_type("float") == 3 && nvg_reflect_data_type("float4") == 6 && nvg_reflect_data_type("half3") == 18);
    CHECK(nvg_reflect_data_type("uint2") == 34 && nvg_reflect_data_type("ushort") == 41 && nvg_reflect_data_type("uchar4") == 52);
    CHECK(nvg_reflect_data_type("float4x4") == 15 && nvg_reflect_data_type("half2x3") == 21 && nvg_reflect_data_type("bool") == 53);
    CHECK(nvg_reflect_data_type("ulong") == 85 && nvg_reflect_data_type("int") == 29 && nvg_reflect_data_type("bfloat2") == 122);
    CHECK(nvg_reflect_data_type("Args") == 0 && nvg_reflect_data_type("float5") == 0 && nvg_reflect_data_type(NULL) == 0);
    CHECK(nvg_reflect_texture_type("texture2d<float, sample>") == 2 && nvg_reflect_texture_type("texture2d_array<half>") == 3);
    CHECK(nvg_reflect_texture_type("depthcube_array<float>") == 6 && nvg_reflect_texture_type("texture_buffer<float, read>") == 9);
    CHECK(nvg_reflect_texture_type("texture2d_ms_array<float>") == 8 && nvg_reflect_texture_type("texture3d<uint, read_write>") == 7);
    CHECK(nvg_reflect_texture_type("sampler") == UINT32_MAX);
    /* C-119: a texture's component type (textureDataType) and depth, also of a texture inside an argument buffer */
    CHECK(nvg_reflect_texture_data_type("depth2d<float>") == 3 && nvg_reflect_texture_data_type("depth2d_array<float, sample>") == 3);
    CHECK(nvg_reflect_texture_data_type("texture2d<half, sample>") == 16 && nvg_reflect_texture_data_type("texture3d<uint, read>") == 33);
    CHECK(nvg_reflect_texture_data_type("texture2d<int>") == 29 && nvg_reflect_texture_data_type("texture2d<ushort>") == 41);
    CHECK(nvg_reflect_texture_data_type("texture2d<short>") == 37 && nvg_reflect_texture_data_type("sampler") == 0);
    CHECK(nvg_reflect_texture_data_type(NULL) == 0);
    CHECK(nvg_reflect_texture_is_depth("depth2d<float>") && nvg_reflect_texture_is_depth("depthcube_array<float>"));
    CHECK(!nvg_reflect_texture_is_depth("texture2d<float>") && !nvg_reflect_texture_is_depth(NULL));
    {   /* C-119: a metal::array of handles in an argument buffer is an array (count 1, whole size) */
        struct nvg_reflect_member a = { .kind = NVG_ARG_TEXTURE, .count = 1, .size = 24 }, c = { .kind = NVG_ARG_TEXTURE, .count = 3, .size = 8, .array = 1 },
                                  t = { .kind = NVG_ARG_TEXTURE, .count = 1, .size = 8 }, d = { .kind = NVG_ARG_DATA, .count = 1, .size = 24 };
        uint32_t st = 0;
        CHECK(nvg_reflect_member_array_length(&a, &st) == 3 && st == 8);
        CHECK(nvg_reflect_member_array_length(&c, &st) == 3 && st == 8);
        CHECK(nvg_reflect_member_array_length(&t, &st) == 0 && nvg_reflect_member_array_length(&d, &st) == 0);
        CHECK(nvg_reflect_texture_data_type("array<texture2d<half, sample>, 3>") == 16 && nvg_reflect_texture_type("array<texture2d<half>, 3>") == 2);
        CHECK(nvg_reflect_texture_is_depth("metal::array<depth2d<float>, 2>") && nvg_reflect_texture_data_type("array<float, 3>") == 0);
    }

    /* reflection */
    struct nvg_reflect r;
    CHECK(nvg_reflect_parse(reflect_json, sizeof reflect_json - 1, &r, why, sizeof why) == 0);
    CHECK(!strcmp(r.stage, "kernel") && r.local[0] == 4 && r.local[1] == 2 && r.buffer_mask == 3 && r.max_total_threads == 256);
    CHECK(r.has_arguments && r.nargs == 3);
    if (r.nargs == 3) {   /* SEL-002: the pointer types of the buffers (MTLPointerType): element, size, alignment, argument buffer */
        struct nvg_reflect_pointer pt;
        CHECK(nvg_reflect_arg_pointer(&r.args[0], &pt) == 0 && pt.element_type == NVG_DT_STRUCT && pt.data_size == 56 &&
              pt.alignment == 16 && pt.is_argument_buffer && pt.access == r.args[0].access);
        CHECK(nvg_reflect_arg_pointer(&r.args[1], &pt) == 0 && pt.element_type == NVG_DT_UINT && pt.data_size == 4 &&
              pt.alignment == 4 && !pt.is_argument_buffer);
        CHECK(nvg_reflect_arg_pointer(&r.args[2], &pt) == -1);   /* a texture */
        CHECK(r.args[0].nmembers > 2 && nvg_reflect_member_pointer(&r.args[0].members[2], &pt) == 0 && pt.element_type == NVG_DT_UINT &&
              pt.data_size == 4 && pt.alignment == 4 && !pt.is_argument_buffer);
        CHECK(nvg_reflect_member_pointer(&r.args[0].members[0], &pt) == -1);   /* a texture member */
    }
    if (r.nargs == 3) {
        CHECK(!strcmp(r.args[0].name, "args") && r.args[0].kind == NVG_ARG_BUFFER && r.args[0].indirect && r.args[0].nmembers == 6);
        CHECK(r.args[1].kind == NVG_ARG_BUFFER && r.args[1].index == 1 && r.args[1].access == NVG_BIND_READ_WRITE && r.args[1].data_type == 33);
        CHECK(r.args[2].kind == NVG_ARG_TEXTURE && r.args[2].texture_type == 6 && r.args[2].index == 2);
        CHECK(r.args[0].members[2].kind == NVG_ARG_BUFFER && r.args[0].members[2].access == NVG_BIND_READ_WRITE);
        CHECK(r.args[0].members[4].id == -1 && r.args[0].members[5].data_type == 4);
    }
    l = nvg_reflect_arg_layout(&r, 0, why, sizeof why);
    CHECK(l != NULL);
    if (l) {
        uint32_t off = 0;
        CHECK(l->length == 56 && l->alignment == 16);
        CHECK(nvg_args_find(l, 0, &off) && off == 0 && nvg_args_find(l, 0, NULL)->data_type == NVG_DT_TEXTURE);
        CHECK(nvg_args_find(l, 1, &off) && off == 8 && nvg_args_find(l, 1, NULL)->data_type == NVG_DT_SAMPLER);
        CHECK(nvg_args_find(l, 2, &off) && off == 16 && nvg_args_find(l, 2, NULL)->data_type == NVG_DT_POINTER);
        CHECK(nvg_args_find(l, 3, &off) && off == 24 && nvg_args_find(l, 4, &off) && off == 32);   /* metal::array of 2 */
        CHECK(nvg_args_find(l, 5, &off) && off == 48 && nvg_args_find(l, 5, NULL)->data_type == 4);
        free(l);
    }
    CHECK(nvg_reflect_arg_layout(&r, 1, why, sizeof why) == NULL && strstr(why, "not an argument buffer"));
    CHECK(nvg_reflect_arg_layout(&r, 7, why, sizeof why) == NULL && strstr(why, "no [[buffer(7)]]"));
    nvg_reflect_free(&r);
    /* a plain constant buffer with its struct's members (render reflection: Asphalt 8+'s `cb`, looked up by name), in
     * air2nvvm's "members" form, with a nested struct */
    static const char cbj[] =
        "{\"status\":\"ok\",\"stage\":\"vertex\",\"arguments\":[{\"name\":\"cb\",\"kind\":\"buffer\",\"index\":2,\"count\":1,"
        "\"access\":\"read\",\"type_name\":\"ConstantBuffer\",\"address_space\":2,\"data_size\":112,\"alignment\":16,"
        "\"buffer_size\":112,\"indirect\":false,\"members\":["
        "{\"name\":\"WorldViewProj\",\"offset\":0,\"type_name\":\"float4x4\",\"size\":64,\"count\":1,\"array\":false},"
        "{\"name\":\"Lights\",\"offset\":64,\"type_name\":\"float4\",\"size\":16,\"count\":2,\"array\":true},"
        "{\"name\":\"fog\",\"offset\":96,\"type_name\":\"Fog\",\"size\":16,\"count\":1,\"array\":false,\"members\":["
        "{\"name\":\"color\",\"offset\":0,\"type_name\":\"half4\",\"size\":8,\"count\":1,\"array\":false},"
        "{\"name\":\"density\",\"offset\":8,\"type_name\":\"float\",\"size\":4,\"count\":1,\"array\":false}]}]}]}";
    CHECK(nvg_reflect_parse(cbj, sizeof cbj - 1, &r, why, sizeof why) == 0 && r.nargs == 1);
    if (r.nargs == 1) {
        const struct nvg_reflect_arg *a = &r.args[0];
        CHECK(!a->indirect && a->index == 2 && a->data_size == 112 && a->nmembers == 3);
        if (a->nmembers == 3) {
            CHECK(!strcmp(a->members[0].name, "WorldViewProj") && a->members[0].data_type == 15 && !a->members[0].array &&
                  a->members[0].kind == NVG_ARG_DATA && a->members[0].id == -1);
            CHECK(a->members[1].offset == 64 && a->members[1].array && a->members[1].count == 2 && a->members[1].size == 16 &&
                  a->members[1].data_type == 6);
            CHECK(a->members[2].offset == 96 && a->members[2].nmembers == 2 && a->members[2].data_type == 0);
            if (a->members[2].nmembers == 2)
                CHECK(!strcmp(a->members[2].members[1].name, "density") && a->members[2].members[1].offset == 8 &&
                      a->members[2].members[1].data_type == 3 && a->members[2].members[0].data_type == 19);
        }
    }
    CHECK(nvg_reflect_arg_layout(&r, 2, why, sizeof why) == NULL && strstr(why, "not an argument buffer"));
    nvg_reflect_free(&r);
    /* older reflection without "arguments", and malformed input */
    static const char old[] = "{\"status\":\"ok\",\"stage\":\"kernel\",\"local_size\":[64,1,1],\"buffer_mask\":1}";
    CHECK(nvg_reflect_parse(old, sizeof old - 1, &r, why, sizeof why) == 0 && !r.has_arguments && r.local[0] == 64);
    CHECK(nvg_reflect_arg_layout(&r, 0, why, sizeof why) == NULL && strstr(why, "no named arguments"));
    nvg_reflect_free(&r);
    static const char *badj[] = { "", "{", "{\"status\":\"ok\"", "{\"status\":\"error\"}", "[1,2]", "{\"status\":\"ok\",}",
                                  "{\"status\":\"ok\",\"a\":tru}", "{\"status\":\"ok\",\"a\":\"x}", "{\"status\":\"ok\" \"a\":1}" };
    for (unsigned i = 0; i < sizeof badj / sizeof badj[0]; i++)
        CHECK(nvg_reflect_parse(badj[i], strlen(badj[i]), &r, why, sizeof why) == -1 && r.nargs == 0);
    char deep[200];
    memset(deep, '[', sizeof deep); deep[sizeof deep - 1] = 0;
    CHECK(nvg_reflect_parse(deep, strlen(deep), &r, why, sizeof why) == -1 && strstr(why, "deep"));
    /* every truncation of the real reflection is refused cleanly (ASan watches) */
    for (size_t n = 0; n + 1 < sizeof reflect_json - 1; n++) {
        if (nvg_reflect_parse(reflect_json, n, &r, why, sizeof why) == 0) { failures++; fprintf(stderr, "FAIL truncation %zu parsed\n", n); }
        nvg_reflect_free(&r);
        checks++;
    }
}

/* ==== device ========================================================================================================== */
struct img { VkImage image; VkDeviceMemory memory; VkImageView view; nvg_rid rid; };
static struct img imgs[4];
static unsigned nimgs;
static int lookup(void *ctx, nvg_rid rid, VkImage *image, VkImageAspectFlags *aspect)
{
    (void)ctx;
    for (unsigned i = 0; i < nimgs; i++)
        if (imgs[i].rid == rid) { *image = imgs[i].image; *aspect = VK_IMAGE_ASPECT_COLOR_BIT; return 0; }
    return -1;
}

#define GDPA(d, name) ((PFN_vk##name)nvg_device_gdpa(d)(nvg_device_vk(d), "vk" #name))

/* an image the hazard tracker knows, as the textures package makes them */
static struct img *mk_image(struct nvg_device *d, VkFormat f, uint32_t w, uint32_t h, VkImageUsageFlags usage, int tracked)
{
    VkDevice dev = nvg_device_vk(d);
    struct img *m = &imgs[nimgs++];
    VkImageCreateInfo ci = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, NULL, 0, VK_IMAGE_TYPE_2D, f, { w, h, 1 }, 1, 1,
                             VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL, usage, VK_SHARING_MODE_EXCLUSIVE, 0, NULL,
                             VK_IMAGE_LAYOUT_UNDEFINED };
    CHECK(GDPA(d, CreateImage)(dev, &ci, NULL, &m->image) == VK_SUCCESS);
    VkMemoryRequirements mr;
    GDPA(d, GetImageMemoryRequirements)(dev, m->image, &mr);
    int t = nvg_dev_pick_type(d, mr.memoryTypeBits, 0, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0);
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, mr.size, (uint32_t)t };
    CHECK(t >= 0 && GDPA(d, AllocateMemory)(dev, &ai, NULL, &m->memory) == VK_SUCCESS);
    CHECK(GDPA(d, BindImageMemory)(dev, m->image, m->memory, 0) == VK_SUCCESS);
    VkImageViewCreateInfo vi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, NULL, 0, m->image, VK_IMAGE_VIEW_TYPE_2D, f,
                                 { 0, 0, 0, 0 }, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
    CHECK(GDPA(d, CreateImageView)(dev, &vi, NULL, &m->view) == VK_SUCCESS);
    if (tracked) {
        pthread_mutex_lock(&d->mu);
        m->rid = nvg_rid_alloc(d->rids, m);
        pthread_mutex_unlock(&d->mu);
        struct nvg_hz *hz = nvg_pq_hazards_lock(nvg_device_queue(d));
        CHECK(nvg_hz_add_image(hz, m->rid, 1, 1, NVG_LAYOUT_UNDEFINED) == 0);
        nvg_pq_hazards_unlock(nvg_device_queue(d));
    }
    return m;
}
static void free_images(struct nvg_device *d)
{
    VkDevice dev = nvg_device_vk(d);
    for (unsigned i = 0; i < nimgs; i++) {
        GDPA(d, DestroyImageView)(dev, imgs[i].view, NULL);
        GDPA(d, DestroyImage)(dev, imgs[i].image, NULL);
        GDPA(d, FreeMemory)(dev, imgs[i].memory, NULL);
        if (imgs[i].rid) {
            struct nvg_hz *hz = nvg_pq_hazards_lock(nvg_device_queue(d));
            nvg_hz_remove(hz, imgs[i].rid);
            nvg_pq_hazards_unlock(nvg_device_queue(d));
            pthread_mutex_lock(&d->mu); nvg_rid_free(d->rids, imgs[i].rid, 0); pthread_mutex_unlock(&d->mu);
        }
    }
    nimgs = 0;
}

static struct nvg_buffer *mk(struct nvg_device *d, uint64_t len, uint32_t storage)
{
    struct nvg_buffer *b = NULL;
    CHECK(nvg_buffer_create(d, len, storage, &b) == 0 && b);
    return b;
}
static int run(struct nvg_cmd *c)
{
    CHECK(nvg_cmd_error(c) == 0);
    if (nvg_cmd_error(c)) fprintf(stderr, "  %s\n", nvg_cmd_error_text(c));
    struct nvg_cb *cb = nvg_cmd_cb(c);
    nvg_cb_retain(cb);
    CHECK(nvg_cb_commit(cb) == 0);
    nvg_cmd_release(c);
    nvg_cb_wait_completed(cb);
    int ok = nvg_cb_status(cb) == NVG_CB_COMPLETED;
    nvg_cb_release(cb);
    CHECK(ok);
    return ok;
}

struct build_ctx { struct nvg_device *d; VkShaderModule module; VkPipelineLayout layout; };
static VkResult build(void *ctx, VkPipelineLayout layout, const uint32_t local[3], const uint32_t tg[NVG_TG_SLOTS], VkPipeline *out)
{
    struct build_ctx *b = ctx;
    (void)tg;
    CHECK(layout == b->layout);   /* the device's compute layout, with set 2 (what the integrator's R2 does) */
    VkSpecializationMapEntry me[3] = { { 0, 0, 4 }, { 1, 4, 4 }, { 2, 8, 4 } };
    VkSpecializationInfo si = { 3, me, 12, local };
    VkComputePipelineCreateInfo ci = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, NULL, 0,
                                       { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_COMPUTE_BIT,
                                         b->module, "main", &si }, layout, VK_NULL_HANDLE, 0 };
    return GDPA(b->d, CreateComputePipelines)(nvg_device_vk(b->d), VK_NULL_HANDLE, 1, &ci, NULL, out);
}

static void heap_tests(struct nvg_device *d, struct nvg_cq *q)
{
    char why[200];
    struct nvg_args_heap_info in = nvg_args_heap_info(d);
    printf("heap: ok %u, sampled %u, samplers %u, storage %u, texels %u/%u, texture indices %u, sampler indices %u (%s)\n",
           in.ok, in.count[0], in.count[1], in.count[2], in.count[3], in.count[4], in.textures, in.samplers, in.why);
    CHECK(in.ok && in.textures >= 1000 && in.samplers >= 100);
    CHECK(in.textures <= NVG_ARGS_TEXTURE_INDEX_MASK && in.samplers <= NVG_ARGS_SAMPLER_INDEX_MASK);
    CHECK(nvg_device_heap_layout(d) != VK_NULL_HANDLE && nvg_args_heap_set(d) != VK_NULL_HANDLE);
    struct img *t = mk_image(d, VK_FORMAT_R8G8B8A8_UNORM, 4, 4, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, 0);
    uint32_t i1 = nvg_args_heap_texture(d, t->view, VK_NULL_HANDLE, why, sizeof why);
    uint32_t i2 = nvg_args_heap_texture(d, t->view, VK_NULL_HANDLE, why, sizeof why);
    CHECK(i1 == 1 && i2 == 2);   /* index 0 is "no resource" */
    CHECK(nvg_args_heap_texture(d, VK_NULL_HANDLE, VK_NULL_HANDLE, why, sizeof why) == 0 && strstr(why, "no view"));
    CHECK(nvg_args_heap_sampler(d, VK_NULL_HANDLE, why, sizeof why) == 0);
    CHECK(nvg_args_heap_info(d).live_textures == 2);
    /* a released index is not handed out while earlier GPU work may read it: hold the queue with a command buffer */
    struct nvg_cmd *c = nvg_cmd_create(d, q);
    struct nvg_cb *cb = nvg_cmd_cb(c);
    nvg_cb_retain(cb);
    CHECK(nvg_cb_commit(cb) == 0);
    nvg_cmd_release(c);
    nvg_args_heap_release(d, NVG_ARGS_HEAP_TEXTURE, i1);
    nvg_args_heap_release(d, NVG_ARGS_HEAP_TEXTURE, 0);   /* ignored */
    nvg_cb_wait_completed(cb);
    nvg_cb_release(cb);
    nvg_device_collect(d);
    uint32_t i3 = nvg_args_heap_texture(d, t->view, VK_NULL_HANDLE, why, sizeof why);
    CHECK(i3 == i1);
    nvg_args_heap_release(d, NVG_ARGS_HEAP_TEXTURE, i2);
    nvg_args_heap_release(d, NVG_ARGS_HEAP_TEXTURE, i3);
    nvg_device_collect(d);
    CHECK(nvg_args_heap_info(d).live_textures == 0);
}

static void argument_dispatch_tests(struct nvg_device *d, struct nvg_cq *q)
{
    char why[200];
    VkDevice dev = nvg_device_vk(d);
    /* the device's compute layout: set 0 the stage's arguments, set 1 empty, set 2 the heap */
    VkPipelineLayout l2 = d->layout;

    struct img *tex = mk_image(d, VK_FORMAT_R8G8B8A8_UNORM, 4, 4, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, 1);
    struct img *sto = mk_image(d, VK_FORMAT_R32_UINT, 1, 1, VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, 1);
    nvg_pq_set_image_lookup(nvg_device_queue(d), lookup, NULL);
    VkSamplerCreateInfo sci = { .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = VK_FILTER_NEAREST,
                                .minFilter = VK_FILTER_NEAREST, .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                                .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE };
    VkSampler smp;
    CHECK(GDPA(d, CreateSampler)(dev, &sci, NULL, &smp) == VK_SUCCESS);
    uint32_t ti = nvg_args_heap_texture(d, tex->view, VK_NULL_HANDLE, why, sizeof why);
    uint32_t ii = nvg_args_heap_texture(d, VK_NULL_HANDLE, sto->view, why, sizeof why);
    uint32_t si = nvg_args_heap_sampler(d, smp, why, sizeof why);
    CHECK(ti && ii && si && ti != ii);

    /* the argument buffer, encoded as MTLArgumentEncoder does */
    struct nvg_arg_desc ad[5] = {
        { NVG_DT_TEXTURE, 0, 0, 0, 2, 0 }, { NVG_DT_SAMPLER, 1, 0, 0, 0, 0 }, { NVG_DT_POINTER, 2, 0, 1, 0, 0 },
        { NVG_DT_TEXTURE, 3, 0, 0, 2, 0 }, { NVG_DT_FLOAT + 3, 4, 0, 0, 0, 0 }
    };
    struct nvg_arg_layout *l = nvg_args_layout(ad, 5, why, sizeof why);
    CHECK(l != NULL);
    if (!l) return;
    const uint32_t groups[3] = { 3, 2, 1 }, tg[3] = { 4, 2, 1 }, n = 12 * 4;
    struct nvg_buffer *ab = mk(d, l->length, NVG_STORAGE_SHARED), *out = mk(d, n * 16, NVG_STORAGE_SHARED),
                      *ind = mk(d, 64, NVG_STORAGE_PRIVATE), *src = mk(d, 64, NVG_STORAGE_SHARED);
    uint32_t off;
    nvg_args_find(l, 0, &off); nvg_args_put64(ab->contents, off, ti);
    nvg_args_find(l, 1, &off); nvg_args_put64(ab->contents, off, si);
    nvg_args_find(l, 2, &off); nvg_args_put64(ab->contents, off, out->address);
    nvg_args_find(l, 3, &off); nvg_args_put64(ab->contents, off, ii);
    nvg_args_find(l, 4, &off);
    float k[4] = { 9.0f, 0, 0, 0 };
    memcpy((uint8_t *)ab->contents + off, k, sizeof k);
    memcpy((uint8_t *)src->contents + 4, groups, sizeof groups);   /* the arguments at offset 4, copied by the GPU */
    free(l);

    struct build_ctx bc = { d, VK_NULL_HANDLE, l2 };
    VkShaderModuleCreateInfo mi = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, sizeof args_kernel_spv, args_kernel_spv };
    CHECK(GDPA(d, CreateShaderModule)(dev, &mi, NULL, &bc.module) == VK_SUCCESS);
    struct nvg_kernel *kern = nvg_kernel_create(d, build, &bc, 0);

    struct nvg_cmd *c = nvg_cmd_create(d, q);
    /* blit encoder: clear the two images (as replaceRegion would fill them) and write the indirect arguments */
    struct nvg_hz_use cu[2] = {
        { tex->rid, 0, 1, 0, 1, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE, NVG_LAYOUT_TRANSFER_DST },
        { sto->rid, 0, 1, 0, 1, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE, NVG_LAYOUT_TRANSFER_DST } };
    CHECK(nvg_cmd_point(c, cu, 2) == 0);
    VkClearColorValue cc = { .float32 = { 0.25f, 0.5f, 0.75f, 1.0f } }, cs = { .uint32 = { 1234, 0, 0, 0 } };
    VkImageSubresourceRange rr = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    GDPA(d, CmdClearColorImage)(nvg_cb_vk(c->cb), tex->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &cc, 1, &rr);
    GDPA(d, CmdClearColorImage)(nvg_cb_vk(c->cb), sto->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &cs, 1, &rr);
    CHECK(nvg_blit_copy_buffer(c, src, 4, ind, 8, 12) == 0);
    /* compute encoder: the argument buffer at [[buffer(0)]], what it reaches made resident with useResource */
    CHECK(nvg_compute_begin(c) == 0);
    nvg_compute_set_kernel(c, kern);
    nvg_compute_set_buffer(c, 0, ab, 0);
    CHECK(nvg_args_use(c, tex->rid, NVG_USAGE_READ | NVG_USAGE_SAMPLE, NVG_STAGE_COMPUTE_SHADER) == 0);
    CHECK(nvg_args_use(c, sto->rid, NVG_USAGE_READ, NVG_STAGE_COMPUTE_SHADER) == 0);
    CHECK(nvg_args_use(c, out->rid, NVG_USAGE_WRITE, NVG_STAGE_COMPUTE_SHADER) == 0);
    CHECK(nvg_args_use(c, out->rid, NVG_USAGE_READ, NVG_STAGE_COMPUTE_SHADER) == 0);   /* merged */
    CHECK(nvg_args_use(c, 0, NVG_USAGE_READ, NVG_STAGE_COMPUTE_SHADER) == 0);          /* untracked: ignored */
    const struct nvg_hz_use *eu;
    CHECK(nvg_args_encoder_uses(c, &eu) == 3 && eu[2].access == (NVG_ACCESS_SHADER_READ | NVG_ACCESS_SHADER_WRITE));
    CHECK(eu[0].mip_count == 1 && eu[0].layer_count == 1 && eu[0].layout == NVG_LAYOUT_GENERAL && eu[2].mip_count == 0);
    CHECK(nvg_args_dispatch_indirect(c, ind, 8, tg) == 0);
    nvg_compute_end(c);
    CHECK(nvg_args_encoder_uses(c, &eu) == 0);
    run(c);
    const uint32_t *o = out->contents;
    int good = 1;
    for (uint32_t i = 0; i < n; i++) {
        good &= o[4 * i] == 0xffbf8040u;                  /* (0.25, 0.5, 0.75, 1) through the heap's texture and sampler */
        good &= o[4 * i + 1] == 1234;                      /* the storage image at the same kind of index */
        good &= o[4 * i + 2] == (12u | 4u << 16);          /* threads_per_grid from the GPU's group count */
        good &= o[4 * i + 3] == (3u | 9u << 16);           /* threadgroups_per_grid and the argument buffer's constant */
        if (!good) { fprintf(stderr, "  thread %u: %08x %u %08x %08x\n", i, o[4 * i], o[4 * i + 1], o[4 * i + 2], o[4 * i + 3]); break; }
    }
    CHECK(good);

    /* the same work by a direct dispatch: the uses reach the barrier point through the package's hook */
    memset(out->contents, 0, n * 16);
    c = nvg_cmd_create(d, q);
    CHECK(nvg_compute_begin(c) == 0);
    nvg_compute_set_kernel(c, kern);
    nvg_compute_set_buffer(c, 0, ab, 0);
    CHECK(nvg_args_use(c, tex->rid, NVG_USAGE_SAMPLE, NVG_STAGE_COMPUTE_SHADER) == 0);
    CHECK(nvg_args_use(c, sto->rid, NVG_USAGE_READ, NVG_STAGE_COMPUTE_SHADER) == 0);
    CHECK(nvg_args_use(c, out->rid, NVG_USAGE_WRITE, NVG_STAGE_COMPUTE_SHADER) == 0);
    CHECK(nvg_compute_dispatch_groups(c, groups, tg) == 0);
    nvg_compute_end(c);
    CHECK(nvg_args_encoder_uses(c, &eu) == 0);   /* nvg_compute_end ran the hook's encoder_end */
    run(c);
    good = 1;
    for (uint32_t i = 0; i < n; i++) {
        good &= o[4 * i] == 0xffbf8040u && o[4 * i + 1] == 1234 && o[4 * i + 2] == (12u | 4u << 16) && o[4 * i + 3] == (3u | 9u << 16);
        if (!good) { fprintf(stderr, "  direct, thread %u: %08x %u %08x %08x\n", i, o[4 * i], o[4 * i + 1], o[4 * i + 2], o[4 * i + 3]); break; }
    }
    CHECK(good);

    /* refusals: each ends the command buffer in error with the reason */
    c = nvg_cmd_create(d, q);
    CHECK(nvg_args_dispatch_indirect(c, ind, 0, tg) == -1 && strstr(nvg_cmd_error_text(c), "no compute pipeline"));
    nvg_cmd_release(c);
    c = nvg_cmd_create(d, q);
    CHECK(nvg_compute_begin(c) == 0);
    nvg_compute_set_kernel(c, kern);
    CHECK(nvg_args_dispatch_indirect(c, ind, 2, tg) == -1 && strstr(nvg_cmd_error_text(c), "multiple of 4"));
    nvg_cmd_release(c);
    c = nvg_cmd_create(d, q);
    CHECK(nvg_compute_begin(c) == 0);
    nvg_compute_set_kernel(c, kern);
    CHECK(nvg_args_dispatch_indirect(c, ind, 56, tg) == -1 && strstr(nvg_cmd_error_text(c), "not inside"));
    nvg_cmd_release(c);
    c = nvg_cmd_create(d, q);
    CHECK(nvg_args_use(c, 0x123456789ull, NVG_USAGE_READ, NVG_STAGE_COMPUTE_SHADER) == -1 && strstr(nvg_cmd_error_text(c), "does not track"));
    nvg_cmd_release(c);

    nvg_kernel_destroy(d, kern);
    GDPA(d, DestroyShaderModule)(dev, bc.module, NULL);
    nvg_buffer_destroy(d, ab); nvg_buffer_destroy(d, out); nvg_buffer_destroy(d, ind); nvg_buffer_destroy(d, src);
    nvg_args_heap_release(d, NVG_ARGS_HEAP_TEXTURE, ti);
    nvg_args_heap_release(d, NVG_ARGS_HEAP_TEXTURE, ii);
    nvg_args_heap_release(d, NVG_ARGS_HEAP_SAMPLER, si);
    GDPA(d, DeviceWaitIdle)(dev);
    nvg_device_collect(d);
    GDPA(d, DestroySampler)(dev, smp, NULL);
    free_images(d);
}

/* indirect draws, recorded as the render package does: barriers first, then the pass, then the draws */
static void draw_tests(struct nvg_device *d, struct nvg_cq *q)
{
    VkDevice dev = nvg_device_vk(d);
    if (!nvg_device_caps(d)->draw_indirect_first_instance) { printf("draw tests: no drawIndirectFirstInstance here\n"); return; }
    const uint32_t W = 8, H = 4;
    struct img *rt = mk_image(d, VK_FORMAT_R8G8B8A8_UINT, W, H, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, 0);
    VkAttachmentDescription at = { 0, VK_FORMAT_R8G8B8A8_UINT, VK_SAMPLE_COUNT_1_BIT, VK_ATTACHMENT_LOAD_OP_CLEAR,
                                   VK_ATTACHMENT_STORE_OP_STORE, VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_DONT_CARE,
                                   VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL };
    VkAttachmentReference ar = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkSubpassDescription sp = { 0, VK_PIPELINE_BIND_POINT_GRAPHICS, 0, NULL, 1, &ar, NULL, NULL, 0, NULL };
    VkSubpassDependency dep[2] = {
        { VK_SUBPASS_EXTERNAL, 0, VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT | VK_PIPELINE_STAGE_VERTEX_INPUT_BIT,
          VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, 0 },
        { 0, VK_SUBPASS_EXTERNAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
          VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, 0 } };
    VkRenderPassCreateInfo rpi = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, NULL, 0, 1, &at, 1, &sp, 2, dep };
    VkRenderPass rp;
    CHECK(GDPA(d, CreateRenderPass)(dev, &rpi, NULL, &rp) == VK_SUCCESS);
    VkFramebufferCreateInfo fi = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, NULL, 0, rp, 1, &rt->view, W, H, 1 };
    VkFramebuffer fb;
    CHECK(GDPA(d, CreateFramebuffer)(dev, &fi, NULL, &fb) == VK_SUCCESS);
    VkShaderModule vs, fs;
    VkShaderModuleCreateInfo vmi = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, sizeof args_draw_vert_spv, args_draw_vert_spv };
    VkShaderModuleCreateInfo fmi = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, sizeof args_draw_frag_spv, args_draw_frag_spv };
    CHECK(GDPA(d, CreateShaderModule)(dev, &vmi, NULL, &vs) == VK_SUCCESS && GDPA(d, CreateShaderModule)(dev, &fmi, NULL, &fs) == VK_SUCCESS);
    VkPipelineLayoutCreateInfo pli = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, 0, NULL, 0, NULL };
    VkPipelineLayout pl;
    CHECK(GDPA(d, CreatePipelineLayout)(dev, &pli, NULL, &pl) == VK_SUCCESS);
    VkPipelineShaderStageCreateInfo st[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_VERTEX_BIT, vs, "main", NULL },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fs, "main", NULL } };
    VkPipelineVertexInputStateCreateInfo vi = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO, NULL, 0, 0, NULL, 0, NULL };
    VkPipelineInputAssemblyStateCreateInfo ia = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, NULL, 0,
                                                  VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_FALSE };
    VkViewport vp = { 0, 0, (float)W, (float)H, 0, 1 };
    VkPipelineViewportStateCreateInfo vps = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, NULL, 0, 1, &vp, 1, NULL };
    VkPipelineRasterizationStateCreateInfo rs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
                                                  .polygonMode = VK_POLYGON_MODE_FILL, .cullMode = VK_CULL_MODE_NONE, .lineWidth = 1 };
    VkPipelineMultisampleStateCreateInfo ms = { .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
                                                .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT };
    VkPipelineColorBlendAttachmentState cba = { .colorWriteMask = 0xf };
    VkPipelineColorBlendStateCreateInfo cb = { .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 1,
                                               .pAttachments = &cba };
    VkDynamicState dyn = VK_DYNAMIC_STATE_SCISSOR;
    VkPipelineDynamicStateCreateInfo ds = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, NULL, 0, 1, &dyn };
    VkGraphicsPipelineCreateInfo gi = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, NULL, 0, 2, st, &vi, &ia, NULL, &vps, &rs, &ms,
                                        NULL, &cb, &ds, pl, rp, 0, VK_NULL_HANDLE, 0 };
    VkPipeline pipe;
    CHECK(GDPA(d, CreateGraphicsPipelines)(dev, VK_NULL_HANDLE, 1, &gi, NULL, &pipe) == VK_SUCCESS);

    struct nvg_buffer *ib = mk(d, 64, NVG_STORAGE_SHARED), *idx = mk(d, 16, NVG_STORAGE_SHARED), *rb = mk(d, W * H * 4, NVG_STORAGE_SHARED);
    uint32_t *a = ib->contents;
    a[0] = 3; a[1] = 1; a[2] = 0; a[3] = 5;                  /* draw: 3 vertices, 1 instance, first 0, baseInstance 5 */
    a[4] = 3; a[5] = 1; a[6] = 0; a[7] = 10; a[8] = 7;       /* indexed (at 16): 3 indices, 1 instance, first 0, vertexOffset 10, baseInstance 7 */
    uint16_t *ix = idx->contents;
    ix[0] = 0; ix[1] = 1; ix[2] = 2;

    struct nvg_cmd *c = nvg_cmd_create(d, q);
    struct nvg_hz_use u[3] = { nvg_args_indirect_use(ib),
                               { idx->rid, 0, 0, 0, 0, NVG_STAGE_VERTEX_INPUT, NVG_ACCESS_INDEX_READ, 0 },
                               { rb->rid, 0, 0, 0, 0, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE, 0 } };
    CHECK(u[0].stages == NVG_STAGE_DRAW_INDIRECT && u[0].access == NVG_ACCESS_INDIRECT_COMMAND_READ && u[0].rid == ib->rid);
    CHECK(nvg_cmd_point(c, u, 3) == 0);
    VkCommandBuffer vcb = nvg_cb_vk(c->cb);
    VkClearValue clr = { .color = { .uint32 = { 0, 0, 0, 0 } } };
    VkRenderPassBeginInfo bi = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, NULL, rp, fb, { { 0, 0 }, { W, H } }, 1, &clr };
    GDPA(d, CmdBeginRenderPass)(vcb, &bi, VK_SUBPASS_CONTENTS_INLINE);
    GDPA(d, CmdBindPipeline)(vcb, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
    VkRect2D left = { { 0, 0 }, { W / 2, H } }, right = { { (int32_t)(W / 2), 0 }, { W / 2, H } };
    GDPA(d, CmdSetScissor)(vcb, 0, 1, &left);
    CHECK(nvg_args_draw_indirect(c, vcb, ib, 0) == 0);
    GDPA(d, CmdSetScissor)(vcb, 0, 1, &right);
    GDPA(d, CmdBindIndexBuffer)(vcb, idx->buffer, 0, VK_INDEX_TYPE_UINT16);
    CHECK(nvg_args_draw_indexed_indirect(c, vcb, ib, 16) == 0);
    GDPA(d, CmdEndRenderPass)(vcb);
    VkBufferImageCopy bic = { 0, 0, 0, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, { 0, 0, 0 }, { W, H, 1 } };
    GDPA(d, CmdCopyImageToBuffer)(vcb, rt->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, rb->buffer, 1, &bic);
    run(c);
    const uint8_t *px = rb->contents;
    int good = 1;
    for (uint32_t y = 0; y < H; y++)
        for (uint32_t x = 0; x < W; x++) {
            const uint8_t *p = px + 4 * (y * W + x);
            if (x < W / 2) good &= p[0] == 5 && p[1] == 0 && p[2] == 7 && p[3] == 1;     /* instance 5, provoking vertex 0 */
            else good &= p[0] == 7 && p[1] == 10 && p[2] == 7 && p[3] == 1;               /* instance 7, vertex 0 + 10 */
            if (!good) { fprintf(stderr, "  pixel %u,%u: %u %u %u %u\n", x, y, p[0], p[1], p[2], p[3]); y = H; break; }
        }
    CHECK(good);
    /* refusals */
    c = nvg_cmd_create(d, q);
    CHECK(nvg_args_draw_indirect(c, nvg_cb_vk(c->cb), ib, 50) == -1 && strstr(nvg_cmd_error_text(c), "multiple of 4"));
    nvg_cmd_release(c);
    c = nvg_cmd_create(d, q);
    CHECK(nvg_args_draw_indexed_indirect(c, nvg_cb_vk(c->cb), ib, 48) == -1 && strstr(nvg_cmd_error_text(c), "not inside"));
    nvg_cmd_release(c);
    c = nvg_cmd_create(d, q);
    CHECK(nvg_args_draw_indirect(c, nvg_cb_vk(c->cb), NULL, 0) == -1);
    nvg_cmd_release(c);

    nvg_buffer_destroy(d, ib); nvg_buffer_destroy(d, idx); nvg_buffer_destroy(d, rb);
    GDPA(d, DeviceWaitIdle)(dev);
    GDPA(d, DestroyPipeline)(dev, pipe, NULL);
    GDPA(d, DestroyPipelineLayout)(dev, pl, NULL);
    GDPA(d, DestroyShaderModule)(dev, vs, NULL); GDPA(d, DestroyShaderModule)(dev, fs, NULL);
    GDPA(d, DestroyFramebuffer)(dev, fb, NULL);
    GDPA(d, DestroyRenderPass)(dev, rp, NULL);
    free_images(d);
}

static int dealloc_ran;
static void dealloc(void *ctx) { dealloc_ran++; free(ctx); }

static void nocopy_tests(struct nvg_device *d, struct nvg_cq *q)
{
    char why[200];
    const struct nvg_device_caps *caps = nvg_device_caps(d);
    struct nvg_buffer *b = NULL;
    struct nvg_nocopy *nc = NULL;
    if (!caps->external_memory_host) {
        CHECK(nvg_args_buffer_nocopy(d, why, 4096, &b, &nc, why, sizeof why) == -1 && strstr(why, "external_memory_host") && !b);
        printf("no-copy: the device cannot import host memory: refusal checked\n");
        return;
    }
    /* Five pages rather than four: K1-31 Standin requested 20480 bytes
     * on a 4096-byte-alignment device. Exercise a non-power-of-two size. */
    size_t al = (size_t)caps->host_pointer_alignment, len = 5 * al;
    uint8_t *mem = aligned_alloc(al, len);
    CHECK(mem != NULL);
    memset(mem, 0x11, len);
    CHECK(nvg_args_buffer_nocopy(d, mem + 1, len - al, &b, &nc, why, sizeof why) == -1 && strstr(why, "multiples"));
    {   /* C-006: the refusal names the alignment asked, where the pointer falls in its page and what the length leaves over */
        char want[96];
        snprintf(want, sizeof want, "%zu bytes", al);
        CHECK(strstr(why, want) && strstr(why, "1 byte(s) into its page"));
        CHECK(nvg_args_buffer_nocopy(d, mem, len - 1, &b, &nc, why, sizeof why) == -1);
        snprintf(want, sizeof want, "%zu byte(s) past a page", al - 1);
        CHECK(strstr(why, "0 byte(s) into its page") && strstr(why, want));
    }
    CHECK(nvg_args_buffer_nocopy(d, mem, len - 1, &b, &nc, why, sizeof why) == -1 && !b);
    CHECK(nvg_args_buffer_nocopy(d, (void *)(uintptr_t)(UINTPTR_MAX - (al - 1)), 2 * al, &b, &nc, why, sizeof why) == -1 && !b && !nc);
    CHECK(nvg_args_buffer_nocopy(d, mem, len, &b, &nc, why, sizeof why) == 0 && b && nc);
    if (!b) { free(mem); return; }
    CHECK(b->contents == mem && b->length == len && b->address && b->storage == NVG_STORAGE_SHARED);
    struct nvg_buffer *other = mk(d, len, NVG_STORAGE_SHARED);
    memset(other->contents, 0x5a, len);
    struct nvg_cmd *c = nvg_cmd_create(d, q);
    CHECK(nvg_blit_fill_buffer(c, b, 0, al, 0xab) == 0);                 /* the GPU writes the app's pages */
    CHECK(nvg_blit_copy_buffer(c, other, 0, b, al, al) == 0);            /* and copies into them */
    CHECK(nvg_blit_copy_buffer(c, b, 0, other, 2 * al, 16) == 0);        /* and reads them, after its own write */
    run(c);
    CHECK(mem[0] == 0xab && mem[al - 1] == 0xab && mem[al] == 0x5a && mem[2 * al - 1] == 0x5a && mem[2 * al] == 0x11);
    CHECK(((uint8_t *)other->contents)[2 * al] == 0xab);
    /* the deallocator runs after the GPU finished with the buffer, never before */
    c = nvg_cmd_create(d, q);
    CHECK(nvg_blit_fill_buffer(c, b, 3 * al, al, 0xcd) == 0);
    struct nvg_cb *cb = nvg_cmd_cb(c);
    nvg_cb_retain(cb);
    CHECK(nvg_cb_commit(cb) == 0);
    nvg_cmd_release(c);
    nvg_args_nocopy_destroy(d, b, nc, dealloc, mem);
    nvg_cb_wait_completed(cb);
    nvg_cb_release(cb);
    nvg_device_collect(d);
    CHECK(dealloc_ran == 1);
    nvg_buffer_destroy(d, other);
}

int main(void)
{
    pure_tests();
    char why[256];
    struct nvg_device_info info = { vkGetInstanceProcAddr, 0, 0, "test_args", NULL, 0 };
    struct nvg_device *d = nvg_device_create(&info, why, sizeof why);
    if (!d) {
        printf("test_args: no Vulkan 1.3 device here (%s): device tests skipped, %d checks, %d failures\n", why, checks, failures);
        return failures != 0;
    }
    const struct nvg_device_caps *caps = nvg_device_caps(d);
    printf("device: %s, external host memory %u (align %llu), drawIndirectFirstInstance %u\n",
           caps->props.deviceName, caps->external_memory_host,
           (unsigned long long)caps->host_pointer_alignment, caps->draw_indirect_first_instance);
    VkResult vr;
    struct nvg_cq *q = nvg_cq_create(nvg_device_queue(d), 0, &vr);
    CHECK(q != NULL);
    if (q) {
        heap_tests(d, q);   /* descriptor indexing is part of every NVGMetal device */
        argument_dispatch_tests(d, q);
        if (!getenv("NVG_ARGS_SKIP_DRAW")) draw_tests(d, q);
        nocopy_tests(d, q);
        nvg_cq_destroy(q);
    }
    nvg_device_destroy(d);
    printf("test_args: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
