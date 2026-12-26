/* NVGVideo: what a VideoToolbox encoder hands over, made from nvg_venc's packets. GPL-3.0-only. Pure C11.
 * VideoToolbox (as MP4) wants H.264/HEVC samples length-prefixed with the parameter sets in the format description
 * (avcC/hvcC) and not in the samples; AV1 samples are OBUs without temporal delimiters and the format description carries
 * av1C (AV1 Codec ISO Media File Format Binding, section 2.3). nvg_venc gives Annex B access units and AV1 low-overhead OBUs. */
#ifndef NVG_VTENC_H
#define NVG_VTENC_H
#include <stddef.h>
#include <stdint.h>

/* The parameter sets in nvg_venc_headers' output, in order (H.264 SPS, PPS; HEVC VPS, SPS, PPS): pointers into hdr. */
int nvg_vtenc_param_sets(int codec, const uint8_t *hdr, size_t n, const uint8_t **ps, size_t *ps_len, int max);
/* One packet as a sample. H.264/HEVC: 4-byte lengths, no parameter set or access unit delimiter NAL; AV1: no temporal
 * delimiter OBU. Returns the bytes written, 0 when out is too small or the packet is malformed. */
size_t nvg_vtenc_sample(int codec, const uint8_t *pkt, size_t n, uint8_t *out, size_t cap);
/* av1C (4 bytes + the sequence header OBU) from nvg_venc_headers' AV1 output. Returns its length, 0 when no sequence header. */
size_t nvg_vtenc_av1c(const uint8_t *obus, size_t n, uint8_t *out, size_t cap);
#endif
