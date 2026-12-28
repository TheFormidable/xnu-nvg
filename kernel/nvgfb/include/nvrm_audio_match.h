/*
 * Qué pin de audio del códec HDA corresponde a la pantalla en uso.
 * Especificación: docs/reescritura/nvrm_audio_match.md (formato ELD: especificación pública de HDA).
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 TheFormidable
 */
#ifndef NVRM_AUDIO_MATCH_H
#define NVRM_AUDIO_MATCH_H

#include <stddef.h>
#include <stdint.h>

#define NVRM_ELD_FIXED 20u /* cabecera y bloque base hasta el nombre */
#define NVRM_ELD_NAME_MAX 31u
#define NVRM_ELD_SAD_MAX 15u
#define NVRM_AUDIO_PIN_MAX 64u

/* Lo que distingue una pantalla de otra; los descriptores van sin repetidos, cada uno en 24 bits. */
struct nvrm_audio_identity {
    uint32_t product; /* bytes 16 a 19: fabricante y producto */
    uint32_t sad[NVRM_ELD_SAD_MAX];
    uint8_t sad_count;
    uint8_t connection; /* 0 HDMI, 1 DisplayPort */
    uint8_t name_len;
    uint8_t name[NVRM_ELD_NAME_MAX];
};

static inline int nvrm_audio_has_sad(const struct nvrm_audio_identity *id, uint32_t sad)
{
    for (unsigned i = 0; i < id->sad_count; i++)
        if (id->sad[i] == sad)
            return 1;
    return 0;
}

/* 1 y rellena out si el ELD (versión 2) vale; 0 sin tocarlo. */
static inline int nvrm_audio_identity_parse(const uint8_t *eld, size_t size, struct nvrm_audio_identity *out)
{
    if (!eld || !out || size < NVRM_ELD_FIXED || (eld[0] >> 3) != 2)
        return 0;
    const size_t total = 4u + 4u * (size_t)eld[2];
    const unsigned name_len = eld[4] & 0x1fu, sads = eld[5] >> 4, connection = (eld[5] >> 2) & 3u;
    if (total > size || NVRM_ELD_FIXED + name_len + 3u * sads > total || !sads || connection > 1)
        return 0;

    out->product = (uint32_t)eld[16] | (uint32_t)eld[17] << 8 | (uint32_t)eld[18] << 16 | (uint32_t)eld[19] << 24;
    out->connection = (uint8_t)connection;

    const uint8_t *name = eld + NVRM_ELD_FIXED;
    unsigned len = 0;
    while (len < name_len && name[len] && name[len] != '\n')
        len++;
    while (len && name[len - 1] == ' ')
        len--;
    out->name_len = (uint8_t)len;
    for (unsigned i = 0; i < len; i++)
        out->name[i] = name[i];

    const uint8_t *p = name + name_len;
    out->sad_count = 0;
    for (unsigned i = 0; i < sads; i++, p += 3) {
        const uint32_t sad = (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16;
        if (!nvrm_audio_has_sad(out, sad))
            out->sad[out->sad_count++] = sad;
    }
    return 1;
}

static inline int nvrm_audio_identity_equal(const struct nvrm_audio_identity *a, const struct nvrm_audio_identity *b)
{
    if (a->product != b->product || a->connection != b->connection || a->name_len != b->name_len ||
        a->sad_count != b->sad_count)
        return 0;
    for (unsigned i = 0; i < a->name_len; i++)
        if (a->name[i] != b->name[i])
            return 0;
    for (unsigned i = 0; i < a->sad_count; i++)
        if (!nvrm_audio_has_sad(b, a->sad[i]))
            return 0;
    return 1;
}

/* Índice del único pin con presencia (bit 31), o -1. */
static inline int nvrm_audio_presence_pin(const uint32_t *sense, size_t count)
{
    int found = -1;
    if (!sense)
        return -1;
    for (size_t i = 0; i < count; i++) {
        if (!(sense[i] >> 31))
            continue;
        if (found >= 0)
            return -1;
        found = (int)i;
    }
    return found;
}

static inline int nvrm_audio_snapshot_current(uint32_t version, uint64_t sampled, uint64_t current,
                                              unsigned unavailable, unsigned truncated, unsigned count)
{
    return version == 1 && sampled == current && !unavailable && !truncated && count <= NVRM_AUDIO_PIN_MAX;
}

static inline int nvrm_audio_fallback_allowed(unsigned external, int mst, int config_error)
{
    return external == 1 && !mst && !config_error;
}

static inline int nvrm_audio_port_number(uint8_t pin, unsigned external, uint8_t *port)
{
    if (!port || (external > 1 && pin < 4))
        return 0;
    *port = external > 1 ? (uint8_t)(pin - 4) : 0;
    return 1;
}

#endif
