/* NVGAudio core: display audio (HDMI / DisplayPort) for NVGFramebuffer, from public specifications only
 * (VESA E-EDID 1.4, CTA-861 data blocks, Intel HDA ELD layout). No IOKit, no NVIDIA headers: it builds in the kext
 * and on any host. It decides WHAT the audio side of a connector is (does the sink take audio, which formats, which
 * ELD the HDA pin must show) and WHEN the audio PCI function may sleep; the RM and NVKMS still program the hardware
 * (NV0073_CTRL_CMD_DFP_SET_ELD_AUDIO_CAPS is theirs), this core never writes a register. */
#ifndef NVGAU_CORE_H
#define NVGAU_CORE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NVGAU_MAX_SAD    15u                 /* the ELD SAD_Count field is 4 bits */
#define NVGAU_MAX_NAME   16u                 /* ELD MNL is 5 bits, a monitor name descriptor holds 13 */
#define NVGAU_ELD_MAX    256u
#define NVGAU_MAX_PORTS  16u

enum nvgau_conn { NVGAU_CONN_HDMI = 0, NVGAU_CONN_DP = 1 };   /* ELD Conn_Type values */

enum nvgau_status {
    NVGAU_OK = 0,
    NVGAU_ERR_ARGS,        /* NULL, or a buffer too small */
    NVGAU_ERR_EDID,        /* shorter than 128 bytes, bad header or bad checksum on the base block */
    NVGAU_NO_AUDIO,        /* well-formed EDID, but the sink does not take audio on this connector */
};

const char *nvgau_status_name(enum nvgau_status s);

struct nvgau_caps {
    uint8_t  has_cta;            /* a CTA-861 extension was found */
    uint8_t  cta_rev;
    uint8_t  basic_audio;        /* CTA byte 3 bit 6 */
    uint8_t  is_hdmi;            /* HDMI vendor-specific data block (OUI 00-0C-03) */
    uint8_t  supports_ai;
    uint8_t  sad_count;          /* as the sink sent them; basic audio alone is completed by nvgau_eld_build */
    uint8_t  sad[NVGAU_MAX_SAD][3];
    uint8_t  speaker_alloc;      /* first byte of the speaker allocation data block (0 when absent) */
    uint8_t  audio_sync;         /* ELD Audio_Synch_Delay, units of 2 ms (HDMI latency field) */
    uint8_t  mfg[2], product[2]; /* EDID bytes 8..11, copied as they are */
    uint8_t  name_len;
    char     name[NVGAU_MAX_NAME];
};

/* Parses the audio-related content of an EDID. NVGAU_OK fills *caps even when the sink has no audio (caps->sad_count
 * 0 and basic_audio 0); that case is for nvgau_audio_capable. Never reads past len. */
enum nvgau_status nvgau_edid_parse(const uint8_t *edid, uint32_t len, struct nvgau_caps *caps);

/* The sink takes audio on a connector of this type: DP needs audio descriptors or the basic audio flag; HDMI also
 * needs the HDMI vendor block (a DVI sink on an HDMI port gets no audio, as in the HDMI specification). */
int nvgau_audio_capable(const struct nvgau_caps *caps, enum nvgau_conn conn);

/* ELD version 2 baseline block (Intel HDA specification, "ELD format"). port_id goes to the 8-byte Port_ID field
 * (little endian). With only the basic audio flag a LPCM 2-channel 32/44.1/48 kHz 16/20/24-bit descriptor is added
 * (CTA-861: what basic audio guarantees). Returns the ELD length in bytes, 0 on error; out must hold NVGAU_ELD_MAX. */
uint32_t nvgau_eld_build(const struct nvgau_caps *caps, enum nvgau_conn conn, uint64_t port_id, uint8_t *out,
                         uint32_t out_len);

/* Structure check of an ELD as read back from a pin (header, version, lengths, SAD count). NVGAU_OK or NVGAU_ERR_EDID. */
enum nvgau_status nvgau_eld_check(const uint8_t *eld, uint32_t len);

/* ---- HDA pin sense (verb F09h response) --------------------------------------------------------------------- */
#define NVGAU_PIN_PRESENT   0x80000000u
#define NVGAU_PIN_ELD_VALID 0x40000000u
enum nvgau_pin { NVGAU_PIN_ABSENT = 0, NVGAU_PIN_NO_ELD, NVGAU_PIN_READY };
enum nvgau_pin nvgau_pin_state(uint32_t pin_sense);

/* ---- ports: one slot per connector ---------------------------------------------------------------------------- */
enum { NVGAU_CH_NONE = 0, NVGAU_CH_ADDED = 1, NVGAU_CH_REMOVED = 2, NVGAU_CH_ELD = 4, NVGAU_CH_AUDIO_ON = 8,
       NVGAU_CH_AUDIO_OFF = 16 };

struct nvgau_port {
    uint8_t  used, connected, audio_on;
    uint8_t  conn;               /* enum nvgau_conn */
    uint32_t id;                 /* the connector handle the caller uses */
    uint32_t eld_len;
    uint8_t  eld[NVGAU_ELD_MAX];
    struct nvgau_caps caps;
};

struct nvgau_ports {
    struct nvgau_port p[NVGAU_MAX_PORTS];
};

void nvgau_ports_init(struct nvgau_ports *t);

/* A connector's state changed (or was enumerated again). Returns NVGAU_CH_* bits; table full or bad args -> NVGAU_CH_NONE
 * and *err set when err is not NULL. edid may be NULL while not connected. A bad EDID leaves audio off (the sink is
 * connected but nothing is promised about its audio), never keeps a stale ELD. */
unsigned nvgau_port_update(struct nvgau_ports *t, uint32_t id, enum nvgau_conn conn, int connected, const uint8_t *edid,
                           uint32_t edid_len, enum nvgau_status *err);

/* Drops a connector that no longer exists (NVKMS removed the display). */
unsigned nvgau_port_remove(struct nvgau_ports *t, uint32_t id);

unsigned nvgau_ports_audio_count(const struct nvgau_ports *t);

/* One line for the registry: "0x3:HDMI:audio eld=64 sad=3 name=MSI" separated by ';'. Always NUL terminated. */
size_t nvgau_ports_describe(const struct nvgau_ports *t, char *buf, size_t n);

/* ---- power of the audio PCI function --------------------------------------------------------------------------- */
/* The function may sleep (D3hot) only when no connector has audio on and the RM has not touched it lately. */
int nvgau_pm_target_d3_ok(const struct nvgau_ports *t, int rm_touched);

/* PMCSR with the power state replaced: PME_Status (bit 15, write-1-to-clear) is never written back as 1, so a pending
 * wake event is not discarded. state 0 = D0, 3 = D3hot. */
uint16_t nvgau_pmcsr_with_state(uint16_t pmcsr, unsigned state);

#ifdef __cplusplus
}
#endif

#endif
