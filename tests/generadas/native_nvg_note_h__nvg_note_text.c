// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_note_text (native/nvg_note.h), escrita por Claude */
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
    nvg_note_ring[0].fmt="x";nvg_note_text("hello");
    assert(!nvg_note_ring[0].fmt&&!strcmp(nvg_note_ring[0].text,"hello")&&nvg_note_ring[0].seq==2&&nvg_note_head==1);
    char big[600];memset(big,'a',599);big[599]=0;memset(nvg_note_ring[1].text,'z',NVG_NOTE_LINE);nvg_note_text(big);
    assert(strlen(nvg_note_ring[1].text)==NVG_NOTE_LINE-1&&nvg_note_ring[2].text[0]==0);
    return 0;}
