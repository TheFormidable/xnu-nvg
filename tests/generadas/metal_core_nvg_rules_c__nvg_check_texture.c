// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_check_texture (metal/core/nvg_rules.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_rules.c"

static struct nvg_texture_desc base(void){struct nvg_texture_desc d={NVG_MTL_TEXTURE_2D,70,NVG_MTL_STORAGE_PRIVATE,1,64,64,1,1,1,1,0,0};return d;}
static void chk(struct nvg_texture_desc d,int v,const char*s){struct nvg_check c=nvg_check_texture(&d);assert((int)c.verdict==v);if(s)assert(strstr(c.why,s));}
#define T(v,s,...) do{struct nvg_texture_desc d=base();__VA_ARGS__;chk(d,v,s);}while(0)
int main(void){
 T(0,"ok",(void)0);
 T(1,"pixel format",d.pixel_format=0);
 T(1,"TextureType",d.type=10); T(0,0,d.type=9;d.height=1);
 T(1,"StorageMode",d.storage=4);
 T(1,"zero",d.width=0); T(1,"zero",d.height=0); T(1,"zero",d.depth=0); T(1,"zero",d.mipmaps=0); T(1,"zero",d.array_length=0); T(1,"zero",d.samples=0);
 T(2,"ASTC",d.pixel_format=205); T(2,"Memoryless",d.storage=3);
 T(1,"sample count",d.samples=3); T(1,"sample count",d.samples=16);
 T(0,0,d.type=4;d.samples=2); T(0,0,d.type=4;d.samples=4); T(0,0,d.type=4;d.samples=8); T(0,0,d.type=8;d.samples=4;d.array_length=3);
 T(1,"multisample texture",d.type=4); T(1,"multisample texture",d.samples=4); T(1,"multisample texture",d.type=8);
 T(1,"one mipmap",d.type=4;d.samples=4;d.mipmaps=2);
 T(1,"square",d.type=5;d.height=32); T(1,"square",d.type=6;d.height=32); T(0,0,d.type=5); T(0,0,d.type=6;d.array_length=2);
 T(1,"depth above",d.depth=2); T(0,0,d.type=7;d.depth=4);
 T(1,"array length",d.array_length=2); T(1,"array length",d.type=7;d.array_length=2); T(0,0,d.type=3;d.array_length=2); T(0,0,d.type=1;d.height=1;d.array_length=2);
 T(1,"height 1",d.type=0); T(1,"height 1",d.type=1); T(1,"height 1",d.type=9); T(0,0,d.type=0;d.height=1);
 T(0,0,d.mipmaps=7); T(1,"mipmap levels",d.mipmaps=8);
 T(0,0,d.width=1;d.height=64;d.mipmaps=7); T(0,0,d.width=64;d.height=1;d.mipmaps=7);
 T(0,0,d.type=7;d.depth=256;d.mipmaps=9); T(1,"mipmap levels",d.type=7;d.depth=256;d.mipmaps=10);
 T(1,"mipmap levels",d.width=1;d.height=1;d.mipmaps=2);
 /* BC */
 T(0,0,d.pixel_format=133); T(1,"block-compressed",d.pixel_format=133;d.usage=2); T(1,"block-compressed",d.pixel_format=133;d.usage=4);
 T(1,"block-compressed textures cannot be",d.pixel_format=133;d.type=4;d.samples=4);
 T(1,"1D or buffer",d.pixel_format=133;d.type=0;d.height=1); T(1,"1D or buffer",d.pixel_format=133;d.type=1;d.height=1); T(1,"1D or buffer",d.pixel_format=133;d.type=9;d.height=1);
 /* depth */
 T(1,"depth and stencil",d.pixel_format=252;d.type=7); T(1,"depth and stencil",d.pixel_format=252;d.type=9;d.height=1);
 T(1,"depth and stencil",d.pixel_format=252;d.type=0;d.height=1); T(1,"depth and stencil",d.pixel_format=252;d.type=1;d.height=1);
 T(0,0,d.pixel_format=252;d.usage=5); T(0,0,d.pixel_format=252;d.type=5);
 /* usage */
 T(2,"cannot write",d.pixel_format=11;d.usage=2); T(2,"cannot write",d.pixel_format=253;d.usage=2);
 T(2,"cannot render",d.pixel_format=11;d.usage=6); T(2,"cannot write",d.pixel_format=253;d.usage=6);
 T(0,0,d.pixel_format=81;d.usage=0x17);
 T(0,0,d.usage=2); T(0,0,d.usage=7);
 T(2,"storage image",d.pixel_format=11;d.usage=0x20);
 T(2,"ATOMIC",d.usage=0x20); T(0,0,d.pixel_format=53;d.usage=0x20); T(0,0,d.pixel_format=54;d.usage=0x20);
 T(2,"R32Uint",d.pixel_format=55;d.usage=0x20);
 T(0,0,d.usage=4);
 /* sparse */
 #define S d.sparse=1;d.sparse_page_size=102
 T(0,0,S); T(2,"16",d.sparse=1;d.sparse_page_size=101); T(3,"256",d.sparse=1;d.sparse_page_size=103); T(1,"unknown MTLSparse",d.sparse=1;d.sparse_page_size=7);
 T(1,"Private",S;d.storage=0); T(1,"buffer cannot",S;d.type=9;d.height=1);
 T(2,"1D",S;d.type=0;d.height=1); T(2,"1D",S;d.type=1;d.height=1);
 T(2,"multisample depth",S;d.pixel_format=252;d.type=4;d.samples=4);
 T(0,0,S;d.pixel_format=252); T(0,0,S;d.pixel_format=253); T(0,0,S;d.type=4;d.samples=4);
 T(3,"depth+stencil",S;d.pixel_format=260); T(3,"depth+stencil",S;d.pixel_format=261);
 return 0;}
