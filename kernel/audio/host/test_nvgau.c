/* Host tests of the NVGAudio core: synthetic EDIDs built here, ELD layout, port table, pin sense, PMCSR. */
#include "nvgau_core.h"

#include <stdio.h>
#include <string.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static void fix(uint8_t *b) { unsigned s = 0; b[127] = 0; for (int i = 0; i < 127; i++) s += b[i]; b[127] = (uint8_t)(0u - s); }

static void base(uint8_t *e, int ext, const char *name)
{
    static const uint8_t m[8] = { 0, 255, 255, 255, 255, 255, 255, 0 };
    memset(e, 0, 128 * (size_t)(1 + ext));
    memcpy(e, m, 8);
    e[8] = 0x36; e[9] = 0x74; e[10] = 0x1c; e[11] = 0x00;     /* MSI-like manufacturer, product */
    e[126] = (uint8_t)ext;
    if (name) {
        uint8_t *d = e + 54;
        d[3] = 0xfc;
        memset(d + 5, ' ', 13);
        for (size_t i = 0; name[i] && i < 12; i++) d[5 + i] = (uint8_t)name[i];
        d[5 + strlen(name)] = 0x0a;
    }
    fix(e);
}

/* CTA block: flags = byte 3; db = data block collection */
static void cta(uint8_t *b, uint8_t rev, uint8_t flags, const uint8_t *db, unsigned dbl)
{
    memset(b, 0, 128);
    b[0] = 2; b[1] = rev; b[2] = (uint8_t)(4 + dbl); b[3] = flags;
    if (dbl) memcpy(b + 4, db, dbl);
    fix(b);
}

static unsigned vsdb_hdmi(uint8_t *o, int ai, int lat)
{
    unsigned n = 0;
    o[n++] = (uint8_t)((3u << 5) | (lat ? 10u : 5u));
    o[n++] = 3; o[n++] = 0x0c; o[n++] = 0;
    o[n++] = 0x10; o[n++] = 0x00;
    o[n++] = (uint8_t)(ai ? 0x80 : 0);
    if (lat) { o[n++] = 0x78; o[n++] = 0x80; o[n++] = 20; o[n++] = 11; }
    return n;
}

static uint8_t g[256];

static void t_parse(void)
{
    uint8_t db[64]; unsigned n = 0; struct nvgau_caps c;
    uint8_t aud[] = { (1u << 5) | 6, 0x09, 0x07, 0x07, 0x15, 0x07, 0x50 };   /* LPCM 2ch, AC-3 6ch */
    uint8_t spk[] = { (4u << 5) | 3, 0x01, 0, 0 };

    memcpy(db + n, aud, sizeof(aud)); n += sizeof(aud);
    memcpy(db + n, spk, sizeof(spk)); n += sizeof(spk);
    n += vsdb_hdmi(db + n, 1, 1);
    base(g, 1, "MSI MP242L");
    cta(g + 128, 3, 0x40 | 0x20, db, n);
    CHECK(nvgau_edid_parse(g, 256, &c) == NVGAU_OK);
    CHECK(c.has_cta && c.cta_rev == 3 && c.basic_audio && c.is_hdmi && c.supports_ai);
    CHECK(c.sad_count == 2 && c.sad[0][0] == 0x09 && c.sad[1][0] == 0x15 && c.speaker_alloc == 1);
    CHECK(c.audio_sync == 10);            /* audio latency 11 -> 2 ms * 10 -> 20 ms */
    CHECK(c.name_len == 10 && strcmp(c.name, "MSI MP242L") == 0);
    CHECK(c.mfg[0] == 0x36 && c.product[0] == 0x1c);
    CHECK(nvgau_audio_capable(&c, NVGAU_CONN_HDMI) && nvgau_audio_capable(&c, NVGAU_CONN_DP));

    /* a 5-byte HDMI VSDB has no byte 6: the next block's header must not be read as supports_ai */
    {
        uint8_t shortdb[] = { (3u << 5) | 5, 3, 0x0c, 0, 0x10, 0x00, (4u << 5) | 3, 0x01, 0, 0 };
        uint8_t e[256];
        base(e, 1, "SHORT VSDB");
        cta(e + 128, 3, 0x40, shortdb, sizeof(shortdb));
        CHECK(nvgau_edid_parse(e, 256, &c) == NVGAU_OK && c.is_hdmi && !c.supports_ai && c.speaker_alloc == 1);
    }

    /* errors */
    CHECK(nvgau_edid_parse(NULL, 256, &c) == NVGAU_ERR_ARGS);
    CHECK(nvgau_edid_parse(g, 127, &c) == NVGAU_ERR_EDID);
    g[20] ^= 1;
    CHECK(nvgau_edid_parse(g, 256, &c) == NVGAU_ERR_EDID);          /* bad base checksum */
    g[20] ^= 1;
    g[128 + 10] ^= 1;                                               /* bad CTA checksum: the extension is skipped */
    CHECK(nvgau_edid_parse(g, 256, &c) == NVGAU_OK && !c.has_cta && !nvgau_audio_capable(&c, NVGAU_CONN_DP));
    g[128 + 10] ^= 1;
    CHECK(nvgau_edid_parse(g, 200, &c) == NVGAU_OK && !c.has_cta);  /* extension cut short is not read */
}

static void t_dvi_and_dp(void)
{
    uint8_t db[16]; unsigned n = 0; struct nvgau_caps c;
    uint8_t aud[] = { (1u << 5) | 3, 0x09, 0x07, 0x07 };

    /* DVI sink on an HDMI port: audio descriptors but no HDMI vendor block -> no audio on HDMI, audio on DP */
    memcpy(db, aud, sizeof(aud)); n = sizeof(aud);
    base(g, 1, NULL);
    cta(g + 128, 3, 0x40, db, n);
    CHECK(nvgau_edid_parse(g, 256, &c) == NVGAU_OK && !c.is_hdmi && c.name_len == 0);
    CHECK(!nvgau_audio_capable(&c, NVGAU_CONN_HDMI) && nvgau_audio_capable(&c, NVGAU_CONN_DP));
    /* a data block running past the collection stops the walk without reading beyond it */
    db[0] = (1u << 5) | 31;
    cta(g + 128, 3, 0x40, db, 4);
    CHECK(nvgau_edid_parse(g, 256, &c) == NVGAU_OK && c.sad_count == 0);
    /* EDID 1.3 without extension: no audio at all */
    base(g, 0, NULL);
    CHECK(nvgau_edid_parse(g, 128, &c) == NVGAU_OK && !nvgau_audio_capable(&c, NVGAU_CONN_DP));
    /* revision 2 block with the basic audio flag and no data blocks */
    cta(g + 128, 2, 0x40, NULL, 0); g[126] = 1; fix(g);
    CHECK(nvgau_edid_parse(g, 256, &c) == NVGAU_OK && c.basic_audio && nvgau_audio_capable(&c, NVGAU_CONN_DP));
}

static void t_eld(void)
{
    uint8_t db[64]; unsigned n = 0; struct nvgau_caps c; uint8_t eld[NVGAU_ELD_MAX]; uint32_t len;
    uint8_t aud[] = { (1u << 5) | 6, 0x09, 0x07, 0x07, 0x15, 0x07, 0x50 };

    memcpy(db, aud, sizeof(aud)); n = sizeof(aud);
    n += vsdb_hdmi(db + n, 0, 0);
    base(g, 1, "MSI MP242L");
    cta(g + 128, 3, 0x40, db, n);
    CHECK(nvgau_edid_parse(g, 256, &c) == NVGAU_OK);
    len = nvgau_eld_build(&c, NVGAU_CONN_HDMI, 0x0102030405060708ull, eld, sizeof(eld));
    /* 16 + 10 (name) + 6 (2 SAD) = 32 -> baseline 8 dwords -> 4 + 32 = 36 bytes */
    CHECK(len == 36 && eld[0] == 0x10 && eld[2] == 8);
    CHECK(eld[4] == ((3u << 5) | 10) && eld[5] == ((2u << 4) | 0) && eld[7] == 1);
    CHECK(eld[8] == 8 && eld[15] == 1);                          /* port id little endian */
    CHECK(eld[16] == 0x36 && eld[18] == 0x1c);
    CHECK(memcmp(eld + 20, "MSI MP242L", 10) == 0 && eld[30] == 0x09 && eld[33] == 0x15);
    CHECK(nvgau_eld_check(eld, len) == NVGAU_OK);
    CHECK(nvgau_eld_check(eld, 20) == NVGAU_ERR_EDID);           /* shorter than its own baseline */
    eld[5] = (uint8_t)(15u << 4); CHECK(nvgau_eld_check(eld, len) == NVGAU_ERR_EDID);   /* SAD count beyond the block */
    CHECK(nvgau_eld_build(&c, NVGAU_CONN_DP, 1, eld, sizeof(eld)) != 0 && ((eld[5] >> 2) & 3) == 1);
    CHECK(nvgau_eld_build(&c, NVGAU_CONN_DP, 1, eld, 100) == 0);   /* buffer too small */
    CHECK(nvgau_eld_build(NULL, NVGAU_CONN_DP, 1, eld, sizeof(eld)) == 0);

    /* basic audio only: the guaranteed LPCM descriptor is added */
    base(g, 1, NULL); cta(g + 128, 3, 0x40, NULL, 0);
    CHECK(nvgau_edid_parse(g, 256, &c) == NVGAU_OK);
    len = nvgau_eld_build(&c, NVGAU_CONN_DP, 5, eld, sizeof(eld));
    CHECK(len == 4 + 16 + 4 && (eld[5] >> 4) == 1 && eld[20] == 0x09 && eld[21] == 0x07 && eld[7] == 1);
    CHECK(nvgau_eld_check(eld, len) == NVGAU_OK);

    /* 15 descriptors + longest name fit in 256 */
    memset(&c, 0, sizeof(c)); c.basic_audio = 1; c.sad_count = 15; c.name_len = 13; c.is_hdmi = 1;
    memset(c.name, 'A', 13);
    len = nvgau_eld_build(&c, NVGAU_CONN_HDMI, 0, eld, sizeof(eld));
    CHECK(len == 4 + ((16 + 13 + 45 + 3) / 4) * 4 && len <= NVGAU_ELD_MAX && nvgau_eld_check(eld, len) == NVGAU_OK);
}

static void t_pin(void)
{
    CHECK(nvgau_pin_state(0) == NVGAU_PIN_ABSENT);
    CHECK(nvgau_pin_state(0x80000000u) == NVGAU_PIN_NO_ELD);
    CHECK(nvgau_pin_state(0xc0000000u) == NVGAU_PIN_READY);
    CHECK(nvgau_pin_state(0x40000000u) == NVGAU_PIN_ABSENT);     /* ELD valid without presence is nothing */
}

static void t_ports(void)
{
    struct nvgau_ports t; uint8_t db[64]; unsigned n = 0, ch; enum nvgau_status err; char line[200];
    uint8_t aud[] = { (1u << 5) | 3, 0x09, 0x07, 0x07 };
    uint8_t edid_a[256], edid_b[256], edid_dvi[256];

    memcpy(db, aud, 4); n = 4; n += vsdb_hdmi(db + n, 0, 0);
    base(edid_a, 1, "MSI MP242L"); cta(edid_a + 128, 3, 0x40, db, n);
    base(edid_b, 1, "Other"); cta(edid_b + 128, 3, 0x40, db, n);
    base(edid_dvi, 1, "DVI"); cta(edid_dvi + 128, 3, 0x40, aud, 4);
    nvgau_ports_init(&t);
    CHECK(nvgau_port_update(&t, 3, NVGAU_CONN_HDMI, 0, NULL, 0, &err) == NVGAU_CH_NONE && !t.p[0].connected);
    ch = nvgau_port_update(&t, 3, NVGAU_CONN_HDMI, 1, edid_a, 256, &err);
    CHECK(ch == (NVGAU_CH_ADDED | NVGAU_CH_AUDIO_ON) && err == NVGAU_OK && nvgau_ports_audio_count(&t) == 1);
    CHECK(nvgau_port_update(&t, 3, NVGAU_CONN_HDMI, 1, edid_a, 256, &err) == NVGAU_CH_NONE);   /* same again: no change */
    ch = nvgau_port_update(&t, 3, NVGAU_CONN_HDMI, 1, edid_b, 256, &err);
    CHECK(ch == NVGAU_CH_ELD);                                                                   /* another monitor */
    nvgau_ports_describe(&t, line, sizeof(line));
    CHECK(strcmp(line, "0x3:HDMI:audio eld=28 sad=1 name=Other") == 0);
    /* DVI monitor swapped in: connected, no audio, ELD gone */
    ch = nvgau_port_update(&t, 3, NVGAU_CONN_HDMI, 1, edid_dvi, 256, &err);
    CHECK(ch == NVGAU_CH_AUDIO_OFF && err == NVGAU_NO_AUDIO && t.p[0].eld_len == 0 && nvgau_ports_audio_count(&t) == 0);
    /* bad EDID: connected, audio off, error reported */
    ch = nvgau_port_update(&t, 3, NVGAU_CONN_HDMI, 1, edid_a, 100, &err);
    CHECK(ch == NVGAU_CH_NONE && err == NVGAU_ERR_EDID && !t.p[0].audio_on);
    CHECK(nvgau_port_update(&t, 3, NVGAU_CONN_HDMI, 1, edid_a, 256, &err) == NVGAU_CH_AUDIO_ON);
    /* unplug */
    ch = nvgau_port_update(&t, 3, NVGAU_CONN_HDMI, 0, NULL, 0, &err);
    CHECK(ch == (NVGAU_CH_REMOVED | NVGAU_CH_AUDIO_OFF) && t.p[0].eld_len == 0);
    /* second connector (DP) and the registry line */
    CHECK(nvgau_port_update(&t, 4, NVGAU_CONN_DP, 1, edid_a, 256, &err) == (NVGAU_CH_ADDED | NVGAU_CH_AUDIO_ON));
    nvgau_ports_describe(&t, line, sizeof(line));
    CHECK(strstr(line, "0x3:HDMI:off;0x4:DP:audio eld=") == line);
    /* small buffer: truncated, still NUL terminated */
    nvgau_ports_describe(&t, line, 8);
    CHECK(strlen(line) == 7);
    /* table full */
    for (uint32_t i = 100; i < 100 + NVGAU_MAX_PORTS; i++) nvgau_port_update(&t, i, NVGAU_CONN_DP, 0, NULL, 0, &err);
    CHECK(nvgau_port_update(&t, 999, NVGAU_CONN_DP, 1, edid_a, 256, &err) == NVGAU_CH_NONE && err == NVGAU_ERR_ARGS);
    CHECK(nvgau_port_remove(&t, 4) == (NVGAU_CH_REMOVED | NVGAU_CH_AUDIO_OFF));
    CHECK(nvgau_port_remove(&t, 4) == NVGAU_CH_NONE);
    CHECK(nvgau_port_update(&t, 999, NVGAU_CONN_DP, 1, edid_a, 256, &err) != NVGAU_CH_NONE);   /* slot freed */
}

static void t_pm(void)
{
    struct nvgau_ports t; uint8_t db[16]; unsigned n = 0; uint8_t e[256];
    uint8_t aud[] = { (1u << 5) | 3, 0x09, 0x07, 0x07 };

    nvgau_ports_init(&t);
    CHECK(nvgau_pm_target_d3_ok(&t, 0) && !nvgau_pm_target_d3_ok(&t, 1));
    memcpy(db, aud, 4); n = 4; n += vsdb_hdmi(db + n, 0, 0);
    base(e, 1, NULL); cta(e + 128, 3, 0x40, db, n);
    nvgau_port_update(&t, 1, NVGAU_CONN_HDMI, 1, e, 256, NULL);
    CHECK(!nvgau_pm_target_d3_ok(&t, 0));
    CHECK(nvgau_pmcsr_with_state(0x0003, 0) == 0x0000);
    CHECK(nvgau_pmcsr_with_state(0x0100, 3) == 0x0103);          /* PME_En (bit 8) kept */
    CHECK(nvgau_pmcsr_with_state(0x8003, 0) == 0x0000);          /* PME_Status never written back as 1 */
    CHECK(nvgau_pmcsr_with_state(0x8100, 0) == 0x0100);
}

int main(void)
{
    t_parse(); t_dvi_and_dp(); t_eld(); t_pin(); t_ports(); t_pm();
    printf("nvgau: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
