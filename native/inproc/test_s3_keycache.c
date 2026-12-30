/* SPDX-License-Identifier: GPL-3.0-only
 * Host test of nvg_s3_keycache (no GPU): ids, the cache, the file and its identity. usage: test_s3_keycache <dir> */
#define _POSIX_C_SOURCE 200809L
#include "nvg_s3_keycache.h"
#include "nvg_s3_keys.h"
#include "nvg_s3_donor_spv.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static int same(const struct nvg_s3_id *a, const struct nvg_s3_id *b) { return !memcmp(a, b, sizeof *a); }

static void key(uint8_t k[NVG_S3_KEY_SIZE], uint8_t fill, int stage) {
    memset(k, fill, 16);
    uint32_t s = nvg_s3_key_slot(stage);
    k[16] = (uint8_t)s; k[17] = (uint8_t)(s >> 8); k[18] = (uint8_t)(s >> 16); k[19] = (uint8_t)(s >> 24);
}

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    /* layout ids */
    VkDescriptorSetLayoutBinding b1[2] = { { 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL },
                                           { 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL } };
    VkDescriptorSetLayoutBinding b2[2] = { b1[1], b1[0] };
    VkDescriptorSetLayoutBinding b3[2] = { b1[0], { 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL } };
    VkDescriptorSetLayoutCreateInfo s1 = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, NULL, 0, 2, b1 };
    VkDescriptorSetLayoutCreateInfo s2 = s1, s3 = s1; s2.pBindings = b2; s3.pBindings = b3;
    VkPushConstantRange pc = { VK_SHADER_STAGE_COMPUTE_BIT, 0, 48 }, pc2 = { VK_SHADER_STAGE_COMPUTE_BIT, 0, 64 };
    const VkDescriptorSetLayoutCreateInfo *l1[1] = { &s1 }, *l2[1] = { &s2 }, *l3[1] = { &s3 }, *l4[2] = { NULL, &s1 };
    struct nvg_s3_id i1, i1b, i2, i3, i4, i5, i6;
    nvg_s3_layout_id(1, l1, 1, &pc, &i1); nvg_s3_layout_id(1, l1, 1, &pc, &i1b); nvg_s3_layout_id(1, l2, 1, &pc, &i2);
    nvg_s3_layout_id(1, l3, 1, &pc, &i3); nvg_s3_layout_id(1, l1, 1, &pc2, &i4); nvg_s3_layout_id(2, l4, 1, &pc, &i5);
    nvg_s3_layout_id(0, NULL, 0, NULL, &i6);
    CHECK(same(&i1, &i1b)); CHECK(same(&i1, &i2));   /* equal layouts made apart, bindings in any order */
    CHECK(!same(&i1, &i3)); CHECK(!same(&i1, &i4)); CHECK(!same(&i1, &i5)); CHECK(!same(&i1, &i6));
    VkDescriptorBindingFlags fl[2] = { 0, VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT };
    VkDescriptorSetLayoutBindingFlagsCreateInfo bf = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO, NULL, 2, fl };
    VkDescriptorSetLayoutCreateInfo s5 = s1; s5.pNext = &bf;
    VkDescriptorBindingFlags fl2[2] = { VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT, 0 };   /* the flag follows binding 1 when sorted */
    VkDescriptorSetLayoutBindingFlagsCreateInfo bf2 = bf; bf2.pBindingFlags = fl2;
    VkDescriptorSetLayoutCreateInfo s6 = s2; s6.pNext = &bf2;
    const VkDescriptorSetLayoutCreateInfo *l5[1] = { &s5 }, *l6[1] = { &s6 };
    struct nvg_s3_id i7, i8; nvg_s3_layout_id(1, l5, 1, &pc, &i7); nvg_s3_layout_id(1, l6, 1, &pc, &i8);
    CHECK(!same(&i1, &i7)); CHECK(same(&i7, &i8));

    /* twin ids: input order does not matter, reads and unused slots do / do not */
    struct nvg_s3_twin_spec t1, t2, t3; memset(&t1, 0, sizeof t1);
    t1.n_inputs = 2; t1.in[0] = (struct nvg_s3_twin_input){ 0, 2, 1, 0, 0, 0 }; t1.in[1] = (struct nvg_s3_twin_input){ 1, 1, 1, 2, 1, 0 };
    t1.frag_coord = 3; t1.out_type = 2; t1.out_size = 1;
    t2 = t1; t2.in[0] = t1.in[1]; t2.in[1] = t1.in[0]; t2.in[5].location = 9;   /* garbage past n_inputs */
    t3 = t1; t3.in[0].read = 3;
    struct nvg_s3_id w1, w2, w3; nvg_s3_twin_id(&t1, &w1); nvg_s3_twin_id(&t2, &w2); nvg_s3_twin_id(&t3, &w3);
    CHECK(same(&w1, &w2)); CHECK(!same(&w1, &w3));

    /* the cache */
    struct nvg_s3_device_id dev; memset(&dev, 0, sizeof dev);
    dev.vendor = 0x10de; dev.device = 0x2d58; dev.driver = 0x9b1181c0; memset(dev.uuid, 0xa5, 16);
    dev.global_size = 8; memcpy(dev.global, "\xf0\x57\xc9\x6f\x72\xd6\x37\x77", 8);
    struct nvg_s3_kc kc; nvg_s3_kc_init(&kc, &dev);
    struct nvg_s3_kc_entry ec, eg; memset(&ec, 0, sizeof ec); memset(&eg, 0, sizeof eg);
    ec.kind = NVG_S3_KC_COMPUTE; ec.layout = i1; key(ec.key[0], 0x11, NVG_S3_STAGE_COMPUTE);
    eg.kind = NVG_S3_KC_GRAPHICS; eg.layout = i6; eg.twin = w1;
    key(eg.key[0], 0x22, NVG_S3_STAGE_VERTEX); key(eg.key[1], 0x33, NVG_S3_STAGE_FRAGMENT);
    CHECK(!nvg_s3_kc_put(&kc, &ec)); CHECK(!nvg_s3_kc_put(&kc, &eg));
    struct nvg_s3_id zero; memset(&zero, 0, sizeof zero);
    CHECK(nvg_s3_kc_find(&kc, NVG_S3_KC_COMPUTE, &i2, &zero) != NULL);   /* i2 == i1 */
    CHECK(nvg_s3_kc_find(&kc, NVG_S3_KC_COMPUTE, &i3, &zero) == NULL);
    CHECK(nvg_s3_kc_find(&kc, NVG_S3_KC_GRAPHICS, &i6, &w2) != NULL);
    CHECK(nvg_s3_kc_find(&kc, NVG_S3_KC_GRAPHICS, &i6, &w3) == NULL);
    CHECK(nvg_s3_kc_find(&kc, NVG_S3_KC_COMPUTE, &i6, &w1) == NULL);       /* kind is part of the identity */
    ec.key[0][0] = 0x12; CHECK(!nvg_s3_kc_put(&kc, &ec)); CHECK(kc.n == 2);   /* replace, not add */

    /* serialize, merge, identity */
    size_t n = nvg_s3_kc_serialize(&kc, NULL, 0);
    uint8_t *buf = malloc(n); CHECK(buf && nvg_s3_kc_serialize(&kc, buf, n) == n);
    struct nvg_s3_kc k2; nvg_s3_kc_init(&k2, &dev);
    CHECK(nvg_s3_kc_merge(&k2, buf, n) == NVG_S3_KC_OK); CHECK(k2.n == 2);
    struct nvg_s3_kc_entry *g = nvg_s3_kc_find(&k2, NVG_S3_KC_COMPUTE, &i1, &zero);
    CHECK(g && g->key[0][0] == 0x12 && g->key[0][1] == 0x11);
    struct nvg_s3_device_id d2 = dev; d2.driver++;
    struct nvg_s3_kc k3; nvg_s3_kc_init(&k3, &d2); CHECK(nvg_s3_kc_merge(&k3, buf, n) == NVG_S3_KC_STALE); CHECK(k3.n == 0);
    d2 = dev; d2.global[7] ^= 1; nvg_s3_kc_free(&k3); nvg_s3_kc_init(&k3, &d2);
    CHECK(nvg_s3_kc_merge(&k3, buf, n) == NVG_S3_KC_STALE);
    d2 = dev; d2.uuid[3] ^= 1; nvg_s3_kc_free(&k3); nvg_s3_kc_init(&k3, &d2);
    CHECK(nvg_s3_kc_merge(&k3, buf, n) == NVG_S3_KC_STALE);
    nvg_s3_kc_free(&k3); nvg_s3_kc_init(&k3, &dev);
    buf[100] ^= 1; CHECK(nvg_s3_kc_merge(&k3, buf, n) == NVG_S3_KC_BAD_FILE); buf[100] ^= 1;
    CHECK(nvg_s3_kc_merge(&k3, buf, n - 1) == NVG_S3_KC_BAD_FILE); CHECK(k3.n == 0);
    /* a key in the wrong slot, with a correct checksum: refused whole */
    struct nvg_s3_kc kb; nvg_s3_kc_init(&kb, &dev);
    struct nvg_s3_kc_entry bad = eg; key(bad.key[0], 0x44, NVG_S3_STAGE_FRAGMENT); CHECK(!nvg_s3_kc_put(&kb, &ec)); CHECK(!nvg_s3_kc_put(&kb, &bad));
    size_t bn = nvg_s3_kc_serialize(&kb, NULL, 0); uint8_t *bb = malloc(bn); nvg_s3_kc_serialize(&kb, bb, bn);
    CHECK(nvg_s3_kc_merge(&k3, bb, bn) == NVG_S3_KC_BAD_FILE); CHECK(k3.n == 0);
    free(bb); nvg_s3_kc_free(&kb);
    /* mesh entries (pb31: mesh slot 7, its fragment slot 1): filed apart from graphics, a vertex-slot key refused */
    struct nvg_s3_kc_entry em = eg; em.kind = NVG_S3_KC_MESH;
    key(em.key[0], 0x66, NVG_S3_STAGE_MESH); key(em.key[1], 0x77, NVG_S3_STAGE_FRAGMENT);
    nvg_s3_kc_init(&kb, &dev); CHECK(!nvg_s3_kc_put(&kb, &em)); CHECK(!nvg_s3_kc_put(&kb, &eg)); CHECK(kb.n == 2);
    bn = nvg_s3_kc_serialize(&kb, NULL, 0); bb = malloc(bn); nvg_s3_kc_serialize(&kb, bb, bn);
    struct nvg_s3_kc km; nvg_s3_kc_init(&km, &dev); CHECK(nvg_s3_kc_merge(&km, bb, bn) == NVG_S3_KC_OK);
    struct nvg_s3_kc_entry *mm = nvg_s3_kc_find(&km, NVG_S3_KC_MESH, &i6, &w1);
    CHECK(mm && mm->key[0][16] == 7 && mm->key[0][0] == 0x66 && mm->key[1][16] == 1);
    CHECK(nvg_s3_kc_find(&km, NVG_S3_KC_GRAPHICS, &i6, &w1)->key[0][0] == 0x22);
    free(bb); nvg_s3_kc_free(&kb); nvg_s3_kc_free(&km);
    struct nvg_s3_kc_entry emb = em; key(emb.key[0], 0x66, NVG_S3_STAGE_VERTEX);
    nvg_s3_kc_init(&kb, &dev); CHECK(!nvg_s3_kc_put(&kb, &emb));
    bn = nvg_s3_kc_serialize(&kb, NULL, 0); bb = malloc(bn); nvg_s3_kc_serialize(&kb, bb, bn);
    nvg_s3_kc_init(&km, &dev); CHECK(nvg_s3_kc_merge(&km, bb, bn) == NVG_S3_KC_BAD_FILE);
    free(bb); nvg_s3_kc_free(&kb); nvg_s3_kc_free(&km);

    /* task entries (pb35 ctask: task slot 6, mesh 7, fragment 1): three keys, filed apart; a mesh key in the task's place refused */
    struct nvg_s3_kc_entry et = eg; et.kind = NVG_S3_KC_TASK;
    key(et.key[0], 0x61, NVG_S3_STAGE_TASK); key(et.key[1], 0x62, NVG_S3_STAGE_MESH); key(et.key[2], 0x63, NVG_S3_STAGE_FRAGMENT);
    nvg_s3_kc_init(&kb, &dev); CHECK(!nvg_s3_kc_put(&kb, &et)); CHECK(!nvg_s3_kc_put(&kb, &em)); CHECK(kb.n == 2);
    bn = nvg_s3_kc_serialize(&kb, NULL, 0); bb = malloc(bn); nvg_s3_kc_serialize(&kb, bb, bn);
    CHECK(bb[8] == 2);
    nvg_s3_kc_init(&km, &dev); CHECK(nvg_s3_kc_merge(&km, bb, bn) == NVG_S3_KC_OK);
    mm = nvg_s3_kc_find(&km, NVG_S3_KC_TASK, &i6, &w1);
    CHECK(mm && mm->key[0][16] == 6 && mm->key[1][16] == 7 && mm->key[2][16] == 1 && mm->key[2][0] == 0x63);
    CHECK(nvg_s3_kc_find(&km, NVG_S3_KC_MESH, &i6, &w1)->key[0][0] == 0x66);
    free(bb); nvg_s3_kc_free(&kb); nvg_s3_kc_free(&km);
    struct nvg_s3_kc_entry etb = et; key(etb.key[0], 0x61, NVG_S3_STAGE_MESH);
    nvg_s3_kc_init(&kb, &dev); CHECK(!nvg_s3_kc_put(&kb, &etb));
    bn = nvg_s3_kc_serialize(&kb, NULL, 0); bb = malloc(bn); nvg_s3_kc_serialize(&kb, bb, bn);
    nvg_s3_kc_init(&km, &dev); CHECK(nvg_s3_kc_merge(&km, bb, bn) == NVG_S3_KC_BAD_FILE);
    free(bb); nvg_s3_kc_free(&kb); nvg_s3_kc_free(&km);
    /* a version 1 cache file (two keys per entry, written before task entries existed) still loads */
    {
        nvg_s3_kc_init(&kb, &dev); CHECK(!nvg_s3_kc_put(&kb, &em)); CHECK(!nvg_s3_kc_put(&kb, &ec));
        size_t n2 = nvg_s3_kc_serialize(&kb, NULL, 0); uint8_t *b2 = malloc(n2); nvg_s3_kc_serialize(&kb, b2, n2);
        size_t hdr = n2 - 8 - 2 * (36 + 3 * 20), n1 = hdr + 2 * (36 + 2 * 20) + 8;
        uint8_t *b1 = malloc(n1); memcpy(b1, b2, hdr); b1[8] = 1;
        for (int i = 0; i < 2; i++) memcpy(b1 + hdr + i * (36 + 40), b2 + hdr + i * (36 + 60), 36 + 40);
        uint64_t h = 0xcbf29ce484222325ull; for (size_t i = 0; i < n1 - 8; i++) h = (h ^ b1[i]) * 0x100000001b3ull;
        for (int i = 0; i < 8; i++) b1[n1 - 8 + i] = (uint8_t)(h >> (8 * i));
        nvg_s3_kc_init(&km, &dev); CHECK(nvg_s3_kc_merge(&km, b1, n1) == NVG_S3_KC_OK); CHECK(km.n == 2);
        mm = nvg_s3_kc_find(&km, NVG_S3_KC_MESH, &i6, &w1); CHECK(mm && mm->key[1][0] == 0x77 && mm->key[2][16] == 0);
        b1[hdr] = NVG_S3_KC_TASK;   /* no task entry in a version 1 file */
        h = 0xcbf29ce484222325ull; for (size_t i = 0; i < n1 - 8; i++) h = (h ^ b1[i]) * 0x100000001b3ull;
        for (int i = 0; i < 8; i++) b1[n1 - 8 + i] = (uint8_t)(h >> (8 * i));
        struct nvg_s3_kc kx; nvg_s3_kc_init(&kx, &dev); CHECK(nvg_s3_kc_merge(&kx, b1, n1) == NVG_S3_KC_BAD_FILE);
        nvg_s3_kc_free(&kx); free(b1); free(b2); nvg_s3_kc_free(&kb); nvg_s3_kc_free(&km);
    }

    /* the donor key file: version 3 with the mesh and task keys, versions 1 (no mesh) and 2 (no task) still read, both optional */
    struct nvg_s3_keys dk; memset(&dk, 0, sizeof dk);
    dk.global_size = 8; memcpy(dk.global, dev.global, 8);
    key(dk.key[NVG_S3_KEY_VERTEX], 0x81, NVG_S3_STAGE_VERTEX); key(dk.key[NVG_S3_KEY_FRAGMENT], 0x82, NVG_S3_STAGE_FRAGMENT);
    key(dk.key[NVG_S3_KEY_COMPUTE], 0x83, NVG_S3_STAGE_COMPUTE);
    CHECK(nvg_s3_keys_for(&dk, NVG_S3_STAGE_MESH) == NULL && nvg_s3_keys_for(&dk, NVG_S3_STAGE_VERTEX) == dk.key[0]);
    uint8_t kf[256]; size_t kn = nvg_s3_keys_serialize(&dk, kf, sizeof kf);
    CHECK(kn == 16 + 8 + 5 * 20 && kf[8] == 3);
    struct nvg_s3_keys dr; CHECK(nvg_s3_keys_parse(kf, kn, &dk, &dr) == NVG_S3_KEYS_OK && !nvg_s3_keys_has(&dr, NVG_S3_KEY_MESH));
    key(dk.key[NVG_S3_KEY_MESH], 0x84, NVG_S3_STAGE_MESH); kn = nvg_s3_keys_serialize(&dk, kf, sizeof kf);
    CHECK(nvg_s3_keys_parse(kf, kn, &dk, &dr) == NVG_S3_KEYS_OK && nvg_s3_keys_for(&dr, NVG_S3_STAGE_MESH) == dr.key[NVG_S3_KEY_MESH]);
    CHECK(dr.key[NVG_S3_KEY_MESH][0] == 0x84);
    CHECK(!nvg_s3_keys_has(&dr, NVG_S3_KEY_TASK) && nvg_s3_keys_for(&dr, NVG_S3_STAGE_TASK) == NULL);
    key(dk.key[NVG_S3_KEY_TASK], 0x85, NVG_S3_STAGE_TASK); kn = nvg_s3_keys_serialize(&dk, kf, sizeof kf);
    CHECK(nvg_s3_keys_parse(kf, kn, &dk, &dr) == NVG_S3_KEYS_OK && nvg_s3_keys_for(&dr, NVG_S3_STAGE_TASK) == dr.key[NVG_S3_KEY_TASK]);
    CHECK(dr.key[NVG_S3_KEY_TASK][16] == 6);
    kf[kn - 4] = 7; CHECK(nvg_s3_keys_parse(kf, kn, &dk, &dr) == NVG_S3_KEYS_SHAPE);   /* task key in the mesh slot */
    kf[kn - 4] = 6;
    kf[8] = 2; CHECK(nvg_s3_keys_parse(kf, kn - 20, &dk, &dr) == NVG_S3_KEYS_OK);    /* version 2: four keys */
    CHECK(!nvg_s3_keys_has(&dr, NVG_S3_KEY_TASK) && dr.key[NVG_S3_KEY_MESH][0] == 0x84);
    kf[kn - 24] = 0; CHECK(nvg_s3_keys_parse(kf, kn - 20, &dk, &dr) == NVG_S3_KEYS_SHAPE);   /* mesh key in slot 0 */
    kf[8] = 1; CHECK(nvg_s3_keys_parse(kf, kn - 40, &dk, &dr) == NVG_S3_KEYS_OK);    /* version 1: three keys */
    CHECK(!nvg_s3_keys_has(&dr, NVG_S3_KEY_MESH) && dr.key[NVG_S3_KEY_COMPUTE][0] == 0x83);
    CHECK(nvg_s3_keys_parse(kf, kn - 20, &dk, &dr) == NVG_S3_KEYS_BAD_FILE);              /* version 1 of four keys' size */

    /* files: a first run, then two processes adding their own entries, then a driver update */
    char path[512]; snprintf(path, sizeof path, "%s/s3keys.bin", argv[1]); remove(path);
    struct nvg_s3_kc pa, pb; nvg_s3_kc_init(&pa, &dev); nvg_s3_kc_init(&pb, &dev);
    CHECK(nvg_s3_kc_load(&pa, path) == NVG_S3_KC_NO_FILE);
    CHECK(!nvg_s3_kc_put(&pa, &ec)); CHECK(nvg_s3_kc_save(&pa, path) == NVG_S3_KC_OK);
    CHECK(nvg_s3_kc_load(&pb, path) == NVG_S3_KC_OK); CHECK(pb.n == 1);
    CHECK(!nvg_s3_kc_put(&pb, &eg)); CHECK(nvg_s3_kc_save(&pb, path) == NVG_S3_KC_OK);
    struct nvg_s3_kc_entry e3 = ec; e3.layout = i3; key(e3.key[0], 0x55, NVG_S3_STAGE_COMPUTE);
    CHECK(!nvg_s3_kc_put(&pa, &e3)); CHECK(nvg_s3_kc_save(&pa, path) == NVG_S3_KC_OK);   /* pa had not seen eg */
    struct nvg_s3_kc pc_; nvg_s3_kc_init(&pc_, &dev);
    CHECK(nvg_s3_kc_load(&pc_, path) == NVG_S3_KC_OK); CHECK(pc_.n == 3);
    /* a file nobody else touched is not read back, and still holds everything */
    { struct nvg_s3_kc_entry e4 = e3; e4.layout.b[0] ^= 0x5a; CHECK(pa.written[0]);
      CHECK(!nvg_s3_kc_put(&pa, &e4)); CHECK(nvg_s3_kc_save(&pa, path) == NVG_S3_KC_OK);
      struct nvg_s3_kc pc; nvg_s3_kc_init(&pc, &dev); CHECK(nvg_s3_kc_load(&pc, path) == NVG_S3_KC_OK); CHECK(pc.n == pa.n);
      nvg_s3_kc_free(&pc); }
    struct nvg_s3_kc pd; d2 = dev; d2.driver++; nvg_s3_kc_init(&pd, &d2);
    CHECK(nvg_s3_kc_load(&pd, path) == NVG_S3_KC_STALE); CHECK(pd.n == 0);
    CHECK(!nvg_s3_kc_put(&pd, &ec)); CHECK(nvg_s3_kc_save(&pd, path) == NVG_S3_KC_OK);   /* the stale file is replaced */
    struct nvg_s3_kc pe; nvg_s3_kc_init(&pe, &dev); CHECK(nvg_s3_kc_load(&pe, path) == NVG_S3_KC_STALE);
    remove(path);

    /* M27: the file is shared by every app and lives across builds: each save rewrote it with a quadratic merge (41 ms at
     * 5000 entries), so pipeline creation slowed with use. A save keeps the newest NVG_S3_KC_MAX entries. */
    {
        struct nvg_s3_kc big, rd; nvg_s3_kc_init(&big, &dev); nvg_s3_kc_init(&rd, &dev);
        const uint32_t total = NVG_S3_KC_MAX + 500;
        struct nvg_s3_kc_entry x = ec;
        for (uint32_t v = 0; v < total; v++) { memcpy(x.twin.b, &v, sizeof v); CHECK(!nvg_s3_kc_put(&big, &x)); }
        CHECK(big.n == total);
        CHECK(nvg_s3_kc_save(&big, path) == NVG_S3_KC_OK && big.n == NVG_S3_KC_MAX);
        CHECK(nvg_s3_kc_load(&rd, path) == NVG_S3_KC_OK && rd.n == NVG_S3_KC_MAX);
        uint32_t v = total - 1; memcpy(x.twin.b, &v, sizeof v); CHECK(nvg_s3_kc_find(&rd, x.kind, &x.layout, &x.twin));
        v = 0; memcpy(x.twin.b, &v, sizeof v); CHECK(!nvg_s3_kc_find(&rd, x.kind, &x.layout, &x.twin));
        /* a newer entry another process saved stays; drop keeps the index right */
        v = total; memcpy(x.twin.b, &v, sizeof v); CHECK(!nvg_s3_kc_put(&rd, &x)); CHECK(nvg_s3_kc_save(&rd, path) == NVG_S3_KC_OK);
        CHECK(nvg_s3_kc_save(&big, path) == NVG_S3_KC_OK && nvg_s3_kc_find(&big, x.kind, &x.layout, &x.twin));
        CHECK(nvg_s3_kc_drop(&big, x.kind, &x.layout, &x.twin) == 1 && !nvg_s3_kc_find(&big, x.kind, &x.layout, &x.twin));
        v = total - 1; memcpy(x.twin.b, &v, sizeof v); CHECK(nvg_s3_kc_find(&big, x.kind, &x.layout, &x.twin));
        nvg_s3_kc_free(&big); nvg_s3_kc_free(&rd); remove(path);
    }

    nvg_s3_kc_free(&kc); nvg_s3_kc_free(&k2); nvg_s3_kc_free(&k3); nvg_s3_kc_free(&pa); nvg_s3_kc_free(&pb);
    nvg_s3_kc_free(&pc_); nvg_s3_kc_free(&pd); nvg_s3_kc_free(&pe); free(buf);
    /* nvgm-c3: an id per distinct binary set, and salted donors that differ from each other and from the plain one */
    {
        static const uint8_t b1[] = { 1, 2, 3 }, b2[] = { 1, 2, 4 };
        const uint8_t *p1[2] = { b1, b2 }, *p2[2] = { b2, b1 }; size_t sz[2] = { 3, 3 };
        struct nvg_s3_id x1, x2, x3, x4;
        nvg_s3_binary_id(NULL, 1, p1, sz, &x1); nvg_s3_binary_id(NULL, 1, p2, sz, &x2);
        nvg_s3_binary_id(&w1, 2, p1, sz, &x3); nvg_s3_binary_id(&w1, 2, p2, sz, &x4);
        CHECK(!same(&x1, &x2) && !same(&x3, &x4) && !same(&x1, &x3));
        nvg_s3_binary_id(&w1, 2, p1, sz, &x2); CHECK(same(&x2, &x3));
        x4 = w1; nvg_s3_binary_id(&x4, 2, p1, sz, &x4); CHECK(same(&x4, &x3));   /* base and out the same */
        static const uint32_t none[] = { 0x07230203, 0x10000, 0, 1, 0 };
        CHECK(nvg_s3_spv_salt(none, 5, 1, NULL, 0) == 0);   /* no function */
        CHECK(nvg_s3_spv_salt(none, 3, 1, NULL, 0) == 0);
        const struct { const char *n; const uint32_t *w; size_t len; } d[] = {
            { "c", nvg_s3_donor_c, sizeof nvg_s3_donor_c / 4 }, { "v", nvg_s3_donor_v, sizeof nvg_s3_donor_v / 4 },
            { "f", nvg_s3_donor_f, sizeof nvg_s3_donor_f / 4 }, { "m", nvg_s3_donor_m, sizeof nvg_s3_donor_m / 4 },
            { "t", nvg_s3_donor_t, sizeof nvg_s3_donor_t / 4 } };
        for (size_t i = 0; i < sizeof d / sizeof d[0]; i++) {
            size_t need = nvg_s3_spv_salt(d[i].w, d[i].len, 0x1122334455667788ull, NULL, 0);
            CHECK(need == d[i].len + 8 || need == d[i].len + 12);
            uint32_t *a = calloc(need, 4), *b = calloc(need, 4);
            CHECK(a && b && nvg_s3_spv_salt(d[i].w, d[i].len, 0x1122334455667788ull, a, need) == need);
            CHECK(nvg_s3_spv_salt(d[i].w, d[i].len, 0x1122334455667789ull, b, need) == need);
            CHECK(a && b && memcmp(a, b, need * 4) && a[3] > d[i].w[3]);
            char sp[600]; snprintf(sp, sizeof sp, "%s/salted-%s.spv", argv[1], d[i].n);
            FILE *f = fopen(sp, "wb"); CHECK(f && fwrite(a, 4, need, f) == need); if (f) fclose(f);
            free(a); free(b);
        }
    }
    if (fails) { fprintf(stderr, "KEYCACHE FAIL (%d)\n", fails); return 1; }
    printf("KEYCACHE PASS\n");
    return 0;
}
