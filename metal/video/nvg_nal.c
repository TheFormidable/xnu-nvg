#include "nvg_nal.h"
#include <string.h>

size_t nvg_annexb_split(const uint8_t *buf, size_t n, nvg_nal *out, size_t max)
{
    size_t cnt = 0, i = 0;
    long cur = -1; size_t cur_sc = 0;
    while (i + 3 <= n) {
        if (buf[i] == 0 && buf[i + 1] == 0 && buf[i + 2] == 1) {
            size_t sc = (i > 0 && buf[i - 1] == 0) ? i - 1 : i;
            if (cur >= 0) {
                size_t end = sc;
                while (end > (size_t)cur && buf[end - 1] == 0) end--;
                if (cnt < max && end > (size_t)cur) { out[cnt].data = buf + cur; out[cnt].size = end - (size_t)cur; out[cnt].start_off = cur_sc; }
                if (end > (size_t)cur) cnt++;
            }
            cur = (long)(i + 3); cur_sc = sc; i += 3;
        } else i++;
    }
    if (cur >= 0) {
        size_t end = n;
        while (end > (size_t)cur && buf[end - 1] == 0) end--;
        if (end > (size_t)cur) {
            if (cnt < max) { out[cnt].data = buf + cur; out[cnt].size = end - (size_t)cur; out[cnt].start_off = cur_sc; }
            cnt++;
        }
    }
    return cnt;
}

long nvg_lenpfx_split(const uint8_t *buf, size_t n, int ls, nvg_nal *out, size_t max)
{
    size_t i = 0, cnt = 0;
    if (ls < 1 || ls > 4) return -1;
    while (i < n) {
        if (i + (size_t)ls > n) return -1;
        size_t len = 0;
        for (int k = 0; k < ls; k++) len = (len << 8) | buf[i + k];
        if (len > n - i - (size_t)ls) return -1;
        if (len) {
            if (cnt < max) { out[cnt].data = buf + i + ls; out[cnt].size = len; out[cnt].start_off = i; }
            cnt++;
        }
        i += (size_t)ls + len;
    }
    return (long)cnt;
}

size_t nvg_lenpfx_to_annexb(const uint8_t *buf, size_t n, int ls, uint8_t *out, size_t cap, size_t *offs, size_t max_offs, size_t *noffs)
{
    size_t i = 0, o = 0, k = 0;
    if (ls < 1 || ls > 4) return 0;
    while (i < n) {
        if (i + (size_t)ls > n) return 0;
        size_t len = 0;
        for (int j = 0; j < ls; j++) len = (len << 8) | buf[i + j];
        if (len > n - i - (size_t)ls) return 0;
        if (len) {
            if (o + 4 + len > cap) return 0;
            if (offs && k < max_offs) offs[k] = o;
            k++;
            out[o++] = 0; out[o++] = 0; out[o++] = 0; out[o++] = 1;
            memcpy(out + o, buf + i + ls, len); o += len;
        }
        i += (size_t)ls + len;
    }
    if (noffs) *noffs = k;
    return o;
}

static int add(nvg_ps_list *o, const uint8_t *p, size_t len)
{
    if (o->count >= NVG_MAX_PS_NALS) return -1;
    o->nals[o->count].data = p; o->nals[o->count].size = len; o->nals[o->count].start_off = 0;
    o->count++;
    return 0;
}

int nvg_avcc_parse(const uint8_t *x, size_t n, nvg_ps_list *o)
{
    memset(o, 0, sizeof *o);
    if (n < 7 || x[0] != 1) return -1;
    o->nal_len_size = (x[4] & 3) + 1;
    size_t i = 5; unsigned nsps = x[i++] & 0x1f;
    for (unsigned k = 0; k < nsps; k++) {
        if (i + 2 > n) return -1;
        size_t len = ((size_t)x[i] << 8) | x[i + 1]; i += 2;
        if (len > n - i || add(o, x + i, len)) return -1;
        i += len;
    }
    if (i >= n) return -1;
    unsigned npps = x[i++];
    for (unsigned k = 0; k < npps; k++) {
        if (i + 2 > n) return -1;
        size_t len = ((size_t)x[i] << 8) | x[i + 1]; i += 2;
        if (len > n - i || add(o, x + i, len)) return -1;
        i += len;
    }
    return 0;
}

int nvg_hvcc_parse(const uint8_t *x, size_t n, nvg_ps_list *o)
{
    memset(o, 0, sizeof *o);
    if (n < 23 || x[0] != 1) return -1;
    o->nal_len_size = (x[21] & 3) + 1;
    unsigned narr = x[22]; size_t i = 23;
    for (unsigned a = 0; a < narr; a++) {
        if (i + 3 > n) return -1;
        unsigned cnt = ((unsigned)x[i + 1] << 8) | x[i + 2]; i += 3;
        for (unsigned k = 0; k < cnt; k++) {
            if (i + 2 > n) return -1;
            size_t len = ((size_t)x[i] << 8) | x[i + 1]; i += 2;
            if (len > n - i || add(o, x + i, len)) return -1;
            i += len;
        }
    }
    return 0;
}
