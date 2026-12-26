/* Caja negra de nvrm_audio_match.h: las funciones que usa nvgfb_audio.inc. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "nvrm_audio_match.h"

/* un ELD de HDA versión 2: nombre y descriptores de audio (3 bytes cada uno) */
static size_t eld(uint8_t *e, const char *name, const uint8_t *sad, unsigned n, unsigned conn, uint8_t product)
{
    size_t nl = strlen(name);
    memset(e, 0, 96);
    e[0] = 2 << 3; e[4] = (uint8_t)nl; e[5] = (uint8_t)(n << 4 | conn << 2);
    e[2] = (uint8_t)((16 + nl + 3 * n + 3) / 4);
    e[16] = 0x34; e[17] = 0x6d; e[18] = product; e[19] = 1;
    memcpy(e + 20, name, nl);
    memcpy(e + 20 + nl, sad, 3 * n);
    return 4 + 4 * (size_t)e[2];
}

static int same(const uint8_t *a, size_t an, const uint8_t *b, size_t bn)
{
    struct nvrm_audio_identity x = {}, y = {};
    assert(nvrm_audio_identity_parse(a, an, &x) && nvrm_audio_identity_parse(b, bn, &y));
    return nvrm_audio_identity_equal(&x, &y);
}

int main(void)
{
    uint8_t a[96], b[96];
    const uint8_t s1[6] = { 9, 7, 7, 17, 4, 1 }, s2[6] = { 17, 4, 1, 9, 7, 7 }, s3[9] = { 9, 7, 7, 9, 7, 7, 17, 4, 1 };
    size_t an = eld(a, "MSI MP242L", s1, 2, 0, 1), bn = eld(b, "MSI MP242L", s2, 2, 0, 1);
    struct nvrm_audio_identity id = {};
    assert(nvrm_audio_identity_parse(a, an, &id) && id.sad_count == 2);
    assert(same(a, an, b, bn));                                        /* el orden no cuenta */
    bn = eld(b, "MSI MP242L", s3, 3, 0, 1); assert(same(a, an, b, bn));     /* ni los repetidos */
    bn = eld(b, "MSI MP242L\nx", s1, 2, 0, 1); assert(same(a, an, b, bn));  /* el nombre acaba en el salto */
    bn = eld(b, "OTRO", s1, 2, 0, 1); assert(!same(a, an, b, bn));
    bn = eld(b, "MSI MP242L", s1, 1, 0, 1); assert(!same(a, an, b, bn));
    bn = eld(b, "MSI MP242L", s1, 2, 1, 1); assert(!same(a, an, b, bn));    /* HDMI frente a DisplayPort */
    bn = eld(b, "MSI MP242L", s1, 2, 0, 2); assert(!same(a, an, b, bn));    /* otro producto */

    assert(!nvrm_audio_identity_parse(0, an, &id) && !nvrm_audio_identity_parse(a, 19, &id));
    assert(!nvrm_audio_identity_parse(a, an - 1, &id));                  /* más largo que lo dado */
    bn = eld(b, "X", s1, 0, 0, 1); assert(!nvrm_audio_identity_parse(b, bn, &id));   /* sin audio */
    bn = eld(b, "X", s1, 2, 2, 1); assert(!nvrm_audio_identity_parse(b, bn, &id));   /* conexión desconocida */
    bn = eld(b, "X", s1, 2, 0, 1); b[0] = 3 << 3; assert(!nvrm_audio_identity_parse(b, bn, &id));
    bn = eld(b, "X", s1, 2, 0, 1); b[2] = 4; assert(!nvrm_audio_identity_parse(b, 96, &id));  /* no caben en lo declarado */

    uint32_t sense[3] = { 0, 0x80000000u, 0x40000000u };
    assert(nvrm_audio_presence_pin(sense, 3) == 1 && nvrm_audio_presence_pin(sense, 1) == -1);
    sense[2] = 0xc0000000u; assert(nvrm_audio_presence_pin(sense, 3) == -1 && nvrm_audio_presence_pin(0, 3) == -1);

    assert(nvrm_audio_snapshot_current(1, 5, 5, 0, 0, 64) && !nvrm_audio_snapshot_current(2, 5, 5, 0, 0, 1));
    assert(!nvrm_audio_snapshot_current(1, 4, 5, 0, 0, 1) && !nvrm_audio_snapshot_current(1, 5, 5, 1, 0, 1));
    assert(!nvrm_audio_snapshot_current(1, 5, 5, 0, 1, 1) && !nvrm_audio_snapshot_current(1, 5, 5, 0, 0, 65));

    assert(nvrm_audio_fallback_allowed(1, 0, 0) && !nvrm_audio_fallback_allowed(2, 0, 0) && !nvrm_audio_fallback_allowed(0, 0, 0));
    assert(!nvrm_audio_fallback_allowed(1, 1, 0) && !nvrm_audio_fallback_allowed(1, 0, 1));

    uint8_t port = 9;
    assert(nvrm_audio_port_number(6, 1, &port) && port == 0);
    assert(nvrm_audio_port_number(6, 2, &port) && port == 2);
    assert(!nvrm_audio_port_number(3, 2, &port) && !nvrm_audio_port_number(6, 2, 0));
    puts("PASS test_audio_match");
    return 0;
}
