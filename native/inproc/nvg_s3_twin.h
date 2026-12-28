/* SPDX-License-Identifier: GPL-3.0-only
 *
 * S3 graphics keys (pb21-pb23): the driver takes a vertex binary's key only if the key was made next to a fragment
 * shader that reads, live, exactly the components the pipeline's real fragment shader reads (pb23: one component more
 * and the key is refused; what the fragment computes, and what the vertex shader is, do not matter). So the graphics
 * donor (nvg_s3_keys_donate_spv) needs, per fragment input interface, a fragment shader that reads those components and
 * nothing else: its "twin". This builds the twin's SPIR-V from the interface alone: no code of any Metal shader, every
 * read component folded into one xor so none can be optimized away, written to one output. It never runs: it is only
 * compiled once with the donor vertex shader to get the vertex key.
 *
 * Isaac's decision (2026-12-04 05:22Z): graphics S3 uses twins generated per interface (metal/docs/03). */
#ifndef NVG_S3_TWIN_H
#define NVG_S3_TWIN_H
#include <stddef.h>
#include <stdint.h>

enum nvg_s3_twin_type { NVG_S3_TWIN_F32 = 0, NVG_S3_TWIN_I32 = 1, NVG_S3_TWIN_U32 = 2 };
enum nvg_s3_twin_interp { NVG_S3_TWIN_SMOOTH = 0, NVG_S3_TWIN_FLAT = 1, NVG_S3_TWIN_NOPERSPECTIVE = 2 };
#define NVG_S3_TWIN_CENTROID 1u
#define NVG_S3_TWIN_SAMPLE 2u

struct nvg_s3_twin_input {
    uint8_t location;
    uint8_t size;      /* declared vector size, 1-4 */
    uint8_t read;      /* bit c: component c is read live by the real fragment shader */
    uint8_t type;      /* nvg_s3_twin_type */
    uint8_t interp;    /* nvg_s3_twin_interp */
    uint8_t aux;       /* NVG_S3_TWIN_CENTROID / NVG_S3_TWIN_SAMPLE */
};

#define NVG_S3_TWIN_MAX_INPUTS 32
/* built-ins the real fragment shader reads */
#define NVG_S3_TWIN_FRONT_FACING 1u
#define NVG_S3_TWIN_PRIMITIVE_ID 2u
#define NVG_S3_TWIN_SAMPLE_ID 4u
#define NVG_S3_TWIN_LAYER 8u
#define NVG_S3_TWIN_VIEWPORT_INDEX 16u
/* what the real fragment shader does besides its colour outputs (air2nvvm's fragment twin reflection) */
#define NVG_S3_TWIN_WRITES_DEPTH 32u
#define NVG_S3_TWIN_WRITES_SAMPLE_MASK 64u
#define NVG_S3_TWIN_DISCARDS 128u      /* reflected only: accepted keys (K1 14-dic) show the twin needs no discard */
#define NVG_S3_TWIN_DUAL_SOURCE 256u   /* writes color(0) index(1) */
#define NVG_S3_TWIN_BARY 512u          /* reads BaryCoordKHR (slots 55-57) */
#define NVG_S3_TWIN_BARY_NOPERSP 1024u  /* reads BaryCoordNoPerspKHR (slots 52-54) */

struct nvg_s3_twin_spec {
    unsigned n_inputs;
    struct nvg_s3_twin_input in[NVG_S3_TWIN_MAX_INPUTS];
    uint8_t frag_coord;    /* components of gl_FragCoord read (bit 0 x .. bit 3 w) */
    uint8_t point_coord;   /* components of gl_PointCoord read (bits 0-1) */
    uint32_t builtins;     /* NVG_S3_TWIN_* */
    uint8_t out_type;      /* the location-0 output: nvg_s3_twin_type, */
    uint8_t out_size;      /* and vector size 1-4 */
    /* the outputs of colour attachments 1..n_extra (locations 1..): the fragment shader of a pipeline with several colour
     * attachments writes them all, and a twin that writes only location 0 gave keys the driver refused with the real
     * fragment's pipeline (K1 12-dic, ControlCenter path_exterior/mask_accumulate: 2 colour attachments, the fresh keys
     * refused with VK_PIPELINE_COMPILE_REQUIRED, then Xid 69 at the draw). size 0: no output at that location. */
    uint8_t n_extra;       /* 0-7 */
    uint8_t extra_type[7], extra_size[7];
};

/* SPIR-V 1.0 words of the twin into out (cap words). Returns the word count, which may exceed cap (nothing
 * written past cap: call again with a larger buffer), or 0 for a spec it cannot express (size or location out of
 * range, an input read on no component, an integer input not flat, two inputs at one location). */
size_t nvg_s3_twin_spirv(const struct nvg_s3_twin_spec *spec, uint32_t *out, size_t cap);

#endif
