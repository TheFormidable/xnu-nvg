// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_packet_byte (native/blackwell_packet.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/blackwell_packet.h"

int main(void){ struct nvg_release_packet p; for(int i=0;i<6;i++) p.words[i]=0x11223344u+i*0x01010101u; p.entry[0]=0xa1b2c3d4; p.entry[1]=0x55667788;
 for(int i=0;i<8;i++) assert(nvg_packet_byte(&p,i)==((uint8_t*)p.entry)[i]);
 for(int i=0;i<24;i++) assert(nvg_packet_byte(&p,NVG_CMD_OFFSET+i)==((uint8_t*)p.words)[i]);
 assert(!nvg_packet_byte(&p,8)); assert(!nvg_packet_byte(&p,NVG_CMD_OFFSET-1)); assert(!nvg_packet_byte(&p,NVG_CMD_OFFSET+24)); assert(!nvg_packet_byte(&p,NVG_SEM_OFFSET)); return 0; }
