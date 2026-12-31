// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_unwind_register_image (native/unwind_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/unwind_bridge.c"

static _Alignas(16) uint8_t img[4096];static uint8_t ph[56*65];
static void seg(int i,uint32_t t,uint64_t v,uint64_t m){memcpy(ph+i*56,&t,4);memcpy(ph+i*56+16,&v,8);memcpy(ph+i*56+40,&m,8);}
static void hdr(int ver,int enc,int32_t rel){img[0]=ver;img[1]=enc;memcpy(img+4,&rel,4);}
int main(void){
    uintptr_t b=(uintptr_t)img;size_t S=sizeof img;
    seg(0,1,0,100);seg(1,0x6474e550u,0,16);hdr(1,0x1b,1020);
    assert(nvg_unwind_register_image(0,S,ph,2)==-1);assert(nvg_unwind_register_image(b,0,ph,2)==-1);
    assert(nvg_unwind_register_image(b,S,NULL,2)==-1);assert(nvg_unwind_register_image(b,S,ph,0)==-1);
    assert(nvg_unwind_register_image(b,S,ph,65)==-1);
    assert(nvg_unwind_register_image(b,S,ph,1)==1);
    seg(1,0x6474e550u,S,16);assert(nvg_unwind_register_image(b,S,ph,2)==-1);
    seg(1,0x6474e550u,0,7);assert(nvg_unwind_register_image(b,S,ph,2)==-1);
    seg(1,0x6474e550u,S-8,9);assert(nvg_unwind_register_image(b,S,ph,2)==-1);
    seg(1,0x6474e550u,0,16);
    hdr(2,0x1b,1020);assert(nvg_unwind_register_image(b,S,ph,2)==-1);
    hdr(1,0xff,1020);assert(nvg_unwind_register_image(b,S,ph,2)==-1);
    hdr(1,0x1b,-8);assert(nvg_unwind_register_image(b,S,ph,2)==-1);
    hdr(1,0x1b,S-4);assert(nvg_unwind_register_image(b,S,ph,2)==-1);
    hdr(1,0x1b,1020);assert(nvg_unwind_register_image(b,S,ph,64)==0);
    assert(images[0].base==b&&images[0].eh_frame==b+1024&&!images[1].base);
    assert(nvg_unwind_register_image(b,S,ph,2)==0);assert(!images[1].base);
    hdr(1,0x1b,2044);assert(nvg_unwind_register_image(b,S,ph,2)==-1);
    assert(images[0].eh_frame==b+1024);
    /* segundo hueco y tabla llena */
    images[0].base=1;hdr(1,0x1b,1020);assert(nvg_unwind_register_image(b,S,ph,2)==0&&images[1].base==b);
    for(int i=0;i<IMAGES;i++)images[i].base=i+1;
    assert(nvg_unwind_register_image(b,S,ph,2)==-1);
    return 0;}
