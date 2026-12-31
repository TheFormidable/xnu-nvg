// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_format_class_check (metal/core/nvg_rules.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_rules.c"

static struct nvg_format f;
static void t(int cls,uint32_t mtl,uint32_t vk,uint32_t feat,enum nvg_verdict v,const char *s){ f.cls=cls;f.mtl=mtl;f.vk=vk;f.vk_features=feat; struct nvg_check c=nvg_format_class_check(&f); assert(c.verdict==v); if(s) assert(c.why && !strcmp(c.why,s)); }
int main(void){ struct nvg_check ok=nvg_ok_();
 t(NVG_FMT_ASTC,1,1,1,NVG_UNSUPPORTED,"ASTC: the GPU has no ASTC decoder (textureCompressionASTC_LDR = 0); not emulated, decision of 2026-12-04; use BC1-BC7");
 t(NVG_FMT_ETC,1,1,1,NVG_UNSUPPORTED,"ETC2/EAC: the GPU has no ETC2 decoder (textureCompressionETC2 = 0); not emulated");
 t(NVG_FMT_PVRTC,1,1,1,NVG_UNSUPPORTED,"PVRTC: only Apple GPU families decode it; this device claims none");
 t(NVG_FMT_APPLE,1,1,1,NVG_UNSUPPORTED,"format exists only on Apple GPU families (RG8 sRGB, extended range XR); this device claims none");
 t(NVG_FMT_YUV,1,1,1,NVG_UNSUPPORTED,"GBGR422/BGRG422: no packed 422 format among those the driver reported (n8)");
 t(NVG_FMT_PLAIN,1,1,1,NVG_PENDING,"A8Unorm: R8_UNORM with a (0, 0, 0, R) component swizzle; not wired yet");
 t(NVG_FMT_PLAIN,2,1,1,ok.verdict,0); t(NVG_FMT_PLAIN,0,1,1,ok.verdict,0);
 const char *n="the proprietary driver offers no optimal-tiling image for this format";
 t(NVG_FMT_PLAIN,10,0,1,NVG_UNSUPPORTED,n); t(NVG_FMT_PLAIN,10,9,0,NVG_UNSUPPORTED,n); t(NVG_FMT_PLAIN,10,0,0,NVG_UNSUPPORTED,n);
 t(NVG_FMT_PLAIN,10,9,1,ok.verdict,0); t(NVG_FMT_BC,130,131,1,ok.verdict,0); t(NVG_FMT_DEPTH,252,126,1,ok.verdict,0); }
