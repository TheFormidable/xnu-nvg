/*
 * DDC/CI between NVGFramebuffer (the I2C bus macOS sees, IOFramebuffer::doI2CRequest) and XnuNvgRM (audit PB13).
 * NVGFB fills one request and calls XnuNvgRM::callPlatformFunction(NVG_DDC_FUNCTION, false, &req, 0, 0, 0). NVGRM
 * asks the RM which DDC port drives the display (NV0073_CTRL_CMD_SPECIFIC_GET_I2C_PORTID) and hands the transfer to
 * the RM's own rm_i2c_transfer, which takes the RM locks and picks DP AUX or the I2C engine. Nothing here touches the
 * bus. No NVIDIA or IOKit header: both kexts and the host tests include it.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef NVG_DDC_H
#define NVG_DDC_H

#define NVG_DDC_FUNCTION "nvgDdcTransfer"
#define NVG_DDC_ABI      1u
#define NVG_DDC_MAX      128u
#define NVG_DDC_OFF_ARG  "nvgddc"      /* boot-arg nvgddc=0: no I2C adapters for the RM, no bus for macOS */

enum { NVG_DDC_WRITE = 1, NVG_DDC_READ = 2 };

struct nvg_ddc_req {
    unsigned int  abi;          /* NVG_DDC_ABI */
    unsigned int  gpu_id;       /* NVKMS / RM GPU id */
    unsigned int  display_id;   /* NVKMS display handle = the RM's display id (one bit) */
    unsigned int  op;           /* NVG_DDC_WRITE or NVG_DDC_READ */
    unsigned int  addr7;        /* 7-bit target */
    unsigned int  len;          /* 1..NVG_DDC_MAX */
    unsigned int  status;       /* out: NV_STATUS, 0 when the RM did it */
    unsigned char data[NVG_DDC_MAX];
};

/* What a framebuffer client may reach on a display's DDC lines: the DDC/CI channel (0x37) and the EDID EEPROM (0x50),
 * this one only to read it or to set the one-byte offset before a read; a longer write would program the EEPROM of
 * a monitor that leaves it writable. Anything else (scaler firmware, HDCP) stays out of reach. */
static inline int nvg_ddc_allowed(unsigned int addr7, unsigned int op, unsigned int len)
{
    if (len == 0 || len > NVG_DDC_MAX || (op != NVG_DDC_WRITE && op != NVG_DDC_READ))
        return 0;
    if (addr7 == 0x37)
        return 1;
    return addr7 == 0x50 && (op == NVG_DDC_READ || len == 1);
}

/* IOI2CRequest carries 8-bit addresses (0x6e write, 0x6f read for DDC/CI). The 7-bit address, or 0 when the
 * direction bit does not match the use. */
static inline unsigned int nvg_ddc_addr7(unsigned int addr8, int for_read)
{
    if ((int)(addr8 & 1u) != (for_read ? 1 : 0))
        return 0;
    return addr8 >> 1;
}

/* A DDC/CI reply says its own size: byte 1 is 0x80 | payload, and the frame is payload + 3 (source, length,
 * checksum). The bytes of got that are the frame; got when the reply is not framed. */
static inline unsigned int nvg_ddc_reply_len(const unsigned char *b, unsigned int got)
{
    unsigned int frame;

    if (got < 3 || (b[1] & 0x80u) == 0)
        return got;
    frame = (b[1] & 0x7fu) + 3u;
    return frame < got ? frame : got;
}

/* Wait between the write and the read of an exchange: DDC/CI asks the host for 40 ms; a client may ask for more,
 * at most 500 ms here. */
static inline unsigned int nvg_ddc_delay_ms(unsigned long long requested_ns)
{
    unsigned long long ms = requested_ns / 1000000ull;

    return ms < 40 ? 40u : ms > 500 ? 500u : (unsigned int)ms;
}

#ifdef __cplusplus
extern "C" {
#endif
/* NVGRM (src/nvxnu_ddc.c). Thread context, may block. 0, or -1 with req->status set. */
int nvxnu_ddc_transfer(struct nvg_ddc_req *req);
#ifdef __cplusplus
}
#endif

#endif
