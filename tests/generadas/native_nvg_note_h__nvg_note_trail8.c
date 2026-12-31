// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_note_trail8 (native/nvg_note.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/nvg_note.h"

#include <unistd.h>
#include <fcntl.h>
#include <sys/socket.h>
#undef fprintf
static char L[400][1600];static int NL;
os_log_t os_log_create(const char*a,const char*b){static int d;return (os_log_t)(void*)&d;}
bool os_log_type_enabled(os_log_t l,os_log_type_t t){return 1;}
void _os_log_impl(void*d,os_log_t l,os_log_type_t t,const char*f,uint8_t*buf,uint32_t n){const char*s;memcpy(&s,buf+4,8);assert(NL<400);strcpy(L[NL++],s);}
int main(void){
    alarm(5);
    const char*f="%llu";nvg_note_trail8(f,11,12,13,14,15,16,17,18);
    struct nvg_note_slot*s=&nvg_note_ring[0];
    assert(s->fmt==f&&s->seq==2&&nvg_note_head==1);for(int i=0;i<8;i++)assert(s->a[i]==11+i);
    nvg_note_trail("%llu",9);assert(nvg_note_ring[1].a[0]==9&&nvg_note_ring[1].a[1]==0&&nvg_note_ring[1].a[7]==0);
    return 0;}
