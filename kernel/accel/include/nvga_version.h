/* SPDX-License-Identifier: GPL-3.0-only
 * Parse the RM release reported by NVGRM into the public NVGA major/minor/patch triplet.
 * Keep this independent of IOKit so the exact parser used by both kext clients is host-tested.
 */
#ifndef NVGA_VERSION_H
#define NVGA_VERSION_H

#include <stdint.h>

static inline int nvga_parse_version_triplet(const char *version, uint32_t out[3])
{
    if (!version || !out)
        return 0;

    const uint32_t max_value = (uint32_t)~(uint32_t)0;
    const char *p = version;
    for (unsigned i = 0; i < 3; ++i) {
        if (*p < '0' || *p > '9')
            return 0;

        uint32_t value = 0;
        do {
            const uint32_t digit = (uint32_t)(*p - '0');
            if (value > (max_value - digit) / 10u)
                return 0;
            value = value * 10u + digit;
            ++p;
        } while (*p >= '0' && *p <= '9');

        out[i] = value;
        if (i < 2) {
            if (*p != '.')
                return 0;
            ++p;
        }
    }
    return *p == '\0';
}

#endif
