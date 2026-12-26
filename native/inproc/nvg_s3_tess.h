/* SPDX-License-Identifier: GPL-3.0-only
 *
 * The SPIR-V of a tessellated pipeline's stages that Metal does not have (metal/docs/03 §5 for the principle: what the proprietary compiler
 * makes it keeps making). A Metal tessellated draw is a vertex function (the evaluation stage) and a fragment function; Vulkan needs a
 * vertex stage in front, a control stage that sets the levels, and an evaluation stage behind a patch list. NVGMetal builds the missing two
 * from the pipeline's vertex descriptor as SPIR-V and hands them to NVIDIA's own compiler (the donation of nvg_s3_pipeline.c compiles them
 * and exports their binaries), so the only stages air2nvvm makes are the evaluation (Metal's vertex function) and the fragment.
 *
 *   vertex   one control point per invocation: every vertex attribute passed through at its own location, in its own type
 *   control  the control points passed through, and Metal's tessellation factors (half, 6 per quad patch: 4 edges then 2 inside;
 *            4 per triangle patch: 3 edges then 1 inside) read from the address in push words 10 and 11 and multiplied by the scale of
 *            word 8 (nvg_render.h NVG_TESS_PUSH_*), written as the Vulkan levels; a constant factor step reads the first entry for
 *            every patch
 *   twin     the evaluation stage a donation compiles beside them: it reads exactly the control point components the real one reads (the
 *            keys follow what each stage reads of the previous one, pb52) and writes the fragment twin's inputs
 *
 * Built from the interface alone, run only to be compiled; the pieces here run on any Vulkan device (test_s3_tess.c on lavapipe renders
 * with them). */
#ifndef NVG_S3_TESS_H
#define NVG_S3_TESS_H
#include <stddef.h>
#include <stdint.h>
#include "nvg_s3_twin.h"

#define NVG_S3_TESS_MAX_ATTRS 16
/* the push words the control stage reads (nvg_render.h NVG_TESS_PUSH_SCALE / NVG_TESS_PUSH_FACTORS) */
#define NVG_S3_TESS_PUSH_SCALE 8u
#define NVG_S3_TESS_PUSH_FACTORS 10u

struct nvg_s3_tess_attr {
    uint8_t location;   /* the vertex attribute's index: the location it passes through at */
    uint8_t size;       /* 1-4 components */
    uint8_t type;       /* nvg_s3_twin_type of the attribute's format: f32, i32 or u32 */
    uint8_t read;       /* bit c: the evaluation stage reads component c of this control point input (the twin; 0 = not read) */
};

struct nvg_s3_tess_spec {
    unsigned n_attrs;
    struct nvg_s3_tess_attr attr[NVG_S3_TESS_MAX_ATTRS];
    uint8_t domain;           /* 1 triangles, 2 quads (nvg_render.h NVG_TESS_DOMAIN_*) */
    uint8_t control_points;   /* 1-32 */
    uint8_t per_patch;        /* 1: the factors of patch i are entry i of the buffer; 0: entry 0 for every patch */
    uint8_t spacing;          /* 0 equal, 1 fractional odd, 2 fractional even (for the twin's execution mode) */
    uint8_t ccw;              /* the twin's vertex order */
    uint8_t point_mode;
    uint8_t pow2;             /* Metal's pow2 partitioning: the control stage rounds every factor up to a power of two (spacing 0) */
};

/* SPIR-V 1.5 words (the twin's fragment spec is the input of its writes) into out (cap words). Return the word count, which may exceed cap (nothing written past it: call again with more),
 * or 0 for a spec they cannot express (no attributes, too many, a location past 31, two at one, a size or type out of range, a
 * domain or control point count out of range). */
size_t nvg_s3_tess_vs_spirv(const struct nvg_s3_tess_spec *s, uint32_t *out, size_t cap);
size_t nvg_s3_tess_tcs_spirv(const struct nvg_s3_tess_spec *s, uint32_t *out, size_t cap);
/* frag: the fragment twin's spec, whose inputs the twin writes at their locations (interpolation as the fragment declares it) */
size_t nvg_s3_tess_twin_spirv(const struct nvg_s3_tess_spec *s, const struct nvg_s3_twin_spec *frag, uint32_t *out, size_t cap);

#endif
