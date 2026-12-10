/* NVGVideo: NAL unit layer. Annex B (start codes) is what Vulkan Video wants in the bitstream buffer; VideoToolbox
 * hands over length-prefixed samples (avcC/hvcC) with the parameter sets in the format description's extradata.
 * Apache-2.0. Pure C11. */
#ifndef NVG_NAL_H
#define NVG_NAL_H
#include <stddef.h>
#include <stdint.h>

typedef struct nvg_nal {
    const uint8_t *data;   /* first byte of the NAL header */
    size_t size;           /* NAL bytes (header included, trailing zero bytes of the Annex B stream removed) */
    size_t start_off;      /* offset of the start code (or length prefix) of this NAL in the input */
} nvg_nal;

/* Splits an Annex B buffer. Returns the count; stores up to max. Start codes of 3 or 4 bytes. */
size_t nvg_annexb_split(const uint8_t *buf, size_t n, nvg_nal *out, size_t max);

/* Splits a length-prefixed sample (nal_len_size 1..4 bytes, big endian). Returns the count, or -1 when a length runs past the end. */
long nvg_lenpfx_split(const uint8_t *buf, size_t n, int nal_len_size, nvg_nal *out, size_t max);

/* Rewrites a length-prefixed sample as Annex B (4-byte start codes) into out (capacity cap). Returns bytes written, or 0
 * when it does not fit or the sample is malformed. When offs is not NULL it receives each NAL's start-code offset. */
size_t nvg_lenpfx_to_annexb(const uint8_t *buf, size_t n, int nal_len_size, uint8_t *out, size_t cap, size_t *offs, size_t max_offs, size_t *noffs);

/* avcC (ISO 14496-15) and hvcC extradata: collects the parameter-set NALs (as pointers into the extradata) and the NAL
 * length size. Returns 0 on success. */
#define NVG_MAX_PS_NALS 64
typedef struct nvg_ps_list {
    int nal_len_size;
    size_t count;
    nvg_nal nals[NVG_MAX_PS_NALS];
} nvg_ps_list;
int nvg_avcc_parse(const uint8_t *x, size_t n, nvg_ps_list *out);
int nvg_hvcc_parse(const uint8_t *x, size_t n, nvg_ps_list *out);

#endif
