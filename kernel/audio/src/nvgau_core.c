/* NVGAudio core: see include/nvgau_core.h. Written from the public EDID / CTA-861 / HDA ELD layouts. */
#include "nvgau_core.h"

#include <string.h>

const char *nvgau_status_name(enum nvgau_status s)
{
    switch (s) {
    case NVGAU_OK: return "ok";
    case NVGAU_ERR_ARGS: return "bad arguments";
    case NVGAU_ERR_EDID: return "malformed EDID";
    case NVGAU_NO_AUDIO: return "sink takes no audio";
    }
    return "?";
}

static int block_ok(const uint8_t *b)
{
    unsigned s = 0;
    for (unsigned i = 0; i < 128; i++) s += b[i];
    return (s & 0xff) == 0;
}

/* 18-byte descriptor 0xFC: monitor name, text from byte 5, ended by LF and padded with spaces */
static void take_name(const uint8_t *d, struct nvgau_caps *c)
{
    unsigned n = 0;
    for (unsigned i = 5; i < 18 && n < 13; i++) {
        if (d[i] == 0x0a) break;
        c->name[n++] = (d[i] >= 0x20 && d[i] < 0x7f) ? (char)d[i] : '?';
    }
    while (n && c->name[n - 1] == ' ') n--;
    c->name_len = (uint8_t)n;
    c->name[n] = 0;
}

static void parse_cta(const uint8_t *b, struct nvgau_caps *c)
{
    unsigned d = b[2];

    c->has_cta = 1;
    c->cta_rev = b[1];
    if (b[1] < 3) {                         /* revision 1 and 2 have no data block collection */
        c->basic_audio = (b[3] >> 6) & 1;   /* revision 2 defines the flag; revision 1 has it as 0 */
        return;
    }
    c->basic_audio = (b[3] >> 6) & 1;
    if (d < 4 || d > 127) d = (d > 127) ? 127 : 4;
    for (unsigned i = 4; i < d;) {
        unsigned tag = b[i] >> 5, len = b[i] & 31u;
        const uint8_t *p = &b[i + 1];

        if (i + 1 + len > d) break;         /* a block that runs past the collection ends the walk */
        if (tag == 1) {                     /* audio data block: 3-byte short audio descriptors */
            for (unsigned k = 0; k + 3 <= len && c->sad_count < NVGAU_MAX_SAD; k += 3) {
                memcpy(c->sad[c->sad_count], p + k, 3);
                c->sad_count++;
            }
        } else if (tag == 4 && len >= 3) {  /* speaker allocation */
            c->speaker_alloc = p[0];
        } else if (tag == 3 && len >= 5 && p[0] == 0x03 && p[1] == 0x0c && p[2] == 0x00) {   /* HDMI VSDB */
            c->is_hdmi = 1;
            c->supports_ai = len >= 6 ? (p[5] >> 7) & 1u : 0;      /* payload byte 5 = VSDB byte 6, optional */
            if (len >= 10 && (p[7] & 0x80u) && p[9] >= 1 && p[9] <= 251)   /* audio latency present: 2 ms * (n - 1) */
                c->audio_sync = (uint8_t)(p[9] - 1);
        }
        i += 1 + len;
    }
}

enum nvgau_status nvgau_edid_parse(const uint8_t *edid, uint32_t len, struct nvgau_caps *caps)
{
    static const uint8_t magic[8] = { 0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x00 };
    unsigned ext;

    if (edid == NULL || caps == NULL) return NVGAU_ERR_ARGS;
    memset(caps, 0, sizeof(*caps));
    if (len < 128 || memcmp(edid, magic, 8) != 0 || !block_ok(edid)) return NVGAU_ERR_EDID;
    memcpy(caps->mfg, edid + 8, 2);
    memcpy(caps->product, edid + 10, 2);
    for (unsigned o = 54; o <= 108; o += 18)
        if (edid[o] == 0 && edid[o + 1] == 0 && edid[o + 2] == 0 && edid[o + 3] == 0xfc) take_name(edid + o, caps);
    ext = edid[126];
    for (unsigned k = 1; k <= ext && (k + 1) * 128u <= len; k++) {
        const uint8_t *b = edid + k * 128u;

        if (b[0] == 0x02 && block_ok(b)) {  /* first CTA extension with a good checksum */
            parse_cta(b, caps);
            break;
        }
    }
    return NVGAU_OK;
}

int nvgau_audio_capable(const struct nvgau_caps *c, enum nvgau_conn conn)
{
    if (c == NULL) return 0;
    if (!(c->basic_audio || c->sad_count)) return 0;
    return conn == NVGAU_CONN_DP ? 1 : c->is_hdmi;
}

uint32_t nvgau_eld_build(const struct nvgau_caps *c, enum nvgau_conn conn, uint64_t port_id, uint8_t *out,
                         uint32_t out_len)
{
    uint8_t sad[NVGAU_MAX_SAD][3];
    unsigned nsad, mnl, base, total;

    if (c == NULL || out == NULL || out_len < NVGAU_ELD_MAX || (conn != NVGAU_CONN_HDMI && conn != NVGAU_CONN_DP))
        return 0;
    if (!nvgau_audio_capable(c, conn)) return 0;
    nsad = c->sad_count;
    memcpy(sad, c->sad, sizeof(sad));
    if (nsad == 0) {                        /* basic audio: LPCM, 2 channels, 32/44.1/48 kHz, 16/20/24 bit */
        sad[0][0] = (1u << 3) | 1u; sad[0][1] = 0x07; sad[0][2] = 0x07;
        nsad = 1;
    }
    mnl = c->name_len > NVGAU_MAX_NAME ? NVGAU_MAX_NAME : c->name_len;
    base = (16u + mnl + 3u * nsad + 3u) / 4u;            /* baseline length in dwords */
    total = 4u + base * 4u;
    if (total > NVGAU_ELD_MAX) return 0;
    memset(out, 0, NVGAU_ELD_MAX);
    out[0] = (uint8_t)(2u << 3);                         /* ELD_Ver 2: CEA-861D baseline */
    out[2] = (uint8_t)base;
    out[4] = (uint8_t)((3u << 5) | mnl);                 /* CEA_EDID_Ver 3 (CTA-861-B..), MNL */
    out[5] = (uint8_t)((nsad << 4) | ((unsigned)conn << 2) | ((c->supports_ai ? 1u : 0u) << 1));   /* HDCP unknown: 0 */
    out[6] = c->audio_sync;
    out[7] = c->speaker_alloc ? (uint8_t)(c->speaker_alloc & 0x7f) : 1u;   /* no block: front left/right (basic audio) */
    for (unsigned i = 0; i < 8; i++) out[8 + i] = (uint8_t)(port_id >> (8 * i));
    memcpy(out + 16, c->mfg, 2);
    memcpy(out + 18, c->product, 2);
    memcpy(out + 20, c->name, mnl);
    memcpy(out + 20 + mnl, sad, 3u * nsad);
    return total;
}

enum nvgau_status nvgau_eld_check(const uint8_t *eld, uint32_t len)
{
    unsigned base, mnl, nsad;

    if (eld == NULL || len < 20) return NVGAU_ERR_EDID;
    if ((eld[0] >> 3) != 2u && (eld[0] >> 3) != 1u) return NVGAU_ERR_EDID;
    base = eld[2];
    if (base < 4 || 4u + base * 4u > len || 4u + base * 4u > NVGAU_ELD_MAX) return NVGAU_ERR_EDID;
    mnl = eld[4] & 31u;
    nsad = eld[5] >> 4;
    if (16u + mnl + 3u * nsad > base * 4u) return NVGAU_ERR_EDID;
    if (((eld[5] >> 2) & 3u) > 1u) return NVGAU_ERR_EDID;
    return NVGAU_OK;
}

enum nvgau_pin nvgau_pin_state(uint32_t s)
{
    if (!(s & NVGAU_PIN_PRESENT)) return NVGAU_PIN_ABSENT;
    return (s & NVGAU_PIN_ELD_VALID) ? NVGAU_PIN_READY : NVGAU_PIN_NO_ELD;
}

void nvgau_ports_init(struct nvgau_ports *t)
{
    if (t != NULL) memset(t, 0, sizeof(*t));
}

static struct nvgau_port *find(struct nvgau_ports *t, uint32_t id, int create, int *fresh)
{
    struct nvgau_port *free_slot = NULL;

    for (unsigned i = 0; i < NVGAU_MAX_PORTS; i++) {
        if (t->p[i].used && t->p[i].id == id) return &t->p[i];
        if (!t->p[i].used && free_slot == NULL) free_slot = &t->p[i];
    }
    if (create && free_slot != NULL) {
        memset(free_slot, 0, sizeof(*free_slot));
        free_slot->used = 1;
        free_slot->id = id;
        if (fresh) *fresh = 1;
    }
    return create ? free_slot : NULL;
}

unsigned nvgau_port_update(struct nvgau_ports *t, uint32_t id, enum nvgau_conn conn, int connected, const uint8_t *edid,
                           uint32_t edid_len, enum nvgau_status *err)
{
    struct nvgau_port *p;
    struct nvgau_caps caps;
    uint8_t eld[NVGAU_ELD_MAX];
    uint32_t eld_len = 0;
    unsigned ch = NVGAU_CH_NONE;
    int on = 0, fresh = 0;

    if (err) *err = NVGAU_OK;
    if (t == NULL || (conn != NVGAU_CONN_HDMI && conn != NVGAU_CONN_DP)) {
        if (err) *err = NVGAU_ERR_ARGS;
        return NVGAU_CH_NONE;
    }
    p = find(t, id, 1, &fresh);
    if (p == NULL) {
        if (err) *err = NVGAU_ERR_ARGS;
        return NVGAU_CH_NONE;
    }
    if (connected && edid != NULL) {
        enum nvgau_status s = nvgau_edid_parse(edid, edid_len, &caps);

        if (s != NVGAU_OK) {
            if (err) *err = s;
            memset(&caps, 0, sizeof(caps));
        } else if (nvgau_audio_capable(&caps, conn)) {
            eld_len = nvgau_eld_build(&caps, conn, id, eld, sizeof(eld));
            on = eld_len != 0;
            if (!on && err) *err = NVGAU_NO_AUDIO;
        } else if (err) {
            *err = NVGAU_NO_AUDIO;
        }
    } else {
        memset(&caps, 0, sizeof(caps));
    }
    if (p->connected && !connected) ch |= NVGAU_CH_REMOVED;
    if (!p->connected && connected) ch |= NVGAU_CH_ADDED;
    if (on && !p->audio_on) ch |= NVGAU_CH_AUDIO_ON;
    if (!on && p->audio_on) ch |= NVGAU_CH_AUDIO_OFF;
    if (on && p->audio_on && (p->eld_len != eld_len || memcmp(p->eld, eld, eld_len) != 0)) ch |= NVGAU_CH_ELD;
    (void)fresh;
    p->conn = (uint8_t)conn;
    p->connected = connected ? 1 : 0;
    p->audio_on = on ? 1 : 0;
    p->caps = caps;
    p->eld_len = eld_len;
    memset(p->eld, 0, sizeof(p->eld));
    if (eld_len) memcpy(p->eld, eld, eld_len);
    return ch;
}

unsigned nvgau_port_remove(struct nvgau_ports *t, uint32_t id)
{
    struct nvgau_port *p;
    unsigned ch = NVGAU_CH_NONE;

    if (t == NULL || (p = find(t, id, 0, NULL)) == NULL) return NVGAU_CH_NONE;
    if (p->connected) ch |= NVGAU_CH_REMOVED;
    if (p->audio_on) ch |= NVGAU_CH_AUDIO_OFF;
    memset(p, 0, sizeof(*p));
    return ch;
}

unsigned nvgau_ports_audio_count(const struct nvgau_ports *t)
{
    unsigned n = 0;

    if (t == NULL) return 0;
    for (unsigned i = 0; i < NVGAU_MAX_PORTS; i++) n += t->p[i].used && t->p[i].audio_on;
    return n;
}

static size_t put(char *buf, size_t n, size_t at, const char *s)
{
    while (*s && at + 1 < n) buf[at++] = *s++;
    return at;
}

static size_t put_u(char *buf, size_t n, size_t at, unsigned long v, unsigned base)
{
    char tmp[24];
    unsigned k = 0;

    do { tmp[k++] = "0123456789abcdef"[v % base]; v /= base; } while (v && k < sizeof(tmp));
    while (k && at + 1 < n) buf[at++] = tmp[--k];
    return at;
}

size_t nvgau_ports_describe(const struct nvgau_ports *t, char *buf, size_t n)
{
    size_t at = 0;
    int first = 1;

    if (buf == NULL || n == 0) return 0;
    if (t != NULL)
        for (unsigned i = 0; i < NVGAU_MAX_PORTS; i++) {
            const struct nvgau_port *p = &t->p[i];

            if (!p->used) continue;
            if (!first) at = put(buf, n, at, ";");
            first = 0;
            at = put(buf, n, at, "0x");
            at = put_u(buf, n, at, p->id, 16);
            at = put(buf, n, at, p->conn == NVGAU_CONN_DP ? ":DP:" : ":HDMI:");
            at = put(buf, n, at, !p->connected ? "off" : p->audio_on ? "audio" : "no-audio");
            if (p->audio_on) {
                at = put(buf, n, at, " eld=");
                at = put_u(buf, n, at, p->eld_len, 10);
                at = put(buf, n, at, " sad=");
                at = put_u(buf, n, at, p->eld[5] >> 4, 10);
                if (p->caps.name_len) {
                    at = put(buf, n, at, " name=");
                    at = put(buf, n, at, p->caps.name);
                }
            }
        }
    buf[at] = 0;
    return at;
}

int nvgau_pm_target_d3_ok(const struct nvgau_ports *t, int rm_touched)
{
    return !rm_touched && nvgau_ports_audio_count(t) == 0;
}

uint16_t nvgau_pmcsr_with_state(uint16_t pmcsr, unsigned state)
{
    return (uint16_t)((pmcsr & ~0x8003u) | (state & 3u));
}
