/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg-core textures (nvg_texture.h, nvg_texture_ext.h): MTLTexture over the driver's VkImage.
 *
 *  - Formats and refusals come from nvg_texture_fmt (the generated table measured on the RTX 5050 and the F0 rules):
 *    a format or use the driver does not offer is refused with its reason, never emulated. A8Unorm is R8_UNORM read
 *    through a (0, 0, 0, R) swizzle.
 *  - Optimal tiling in device-local memory from the device allocator, for every storage mode: Metal gives a Shared or
 *    Managed texture no CPU address, so replace / read go through a copy on the package's own queue that completes
 *    before they return. Linear textures (over a buffer, over an IOSurface plane) are copied directly when the caller
 *    gave their CPU address.
 *  - Every image is declared to the physical queue's hazard tracker (UNDEFINED at first) and taken out in its deferred
 *    release; the queue finds an image by its rid through this package's map (its own leaf lock: the queue calls it
 *    without d->mu and sometimes with its hazard lock held).
 *  - Views (newTextureViewWithPixelFormat:...) share their root's image, rid and hazard state; the root lives until its
 *    last view is gone. */
#include "nvg_texture_pkg.h"
#include "nvg_y422.h"
#include <stdio.h>
#include "../../native/nvg_note.h"   /* SPILLED reaches the unified log too */
#include "nvg_facade_flush.h"
#include "nvg_live.h"
#include <unistd.h>
#define NVG_TEX_ASYNC_MAX (16ull << 20)   /* M28: larger uploads go in the pipelined path (waits) */
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* package "argumentos" (nvg_args.h), weak: this package is also built without it */
void nvg_args_attach(struct nvg_device *d) __attribute__((weak));

#include "nvg_texture_crear.inc"
#include "nvg_texture_reciclado.inc"
#include "nvg_texture_vistas.inc"
#include "nvg_texture_cpu.inc"
