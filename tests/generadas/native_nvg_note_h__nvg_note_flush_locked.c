// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_note_flush_locked (native/nvg_note.h), escrita por Claude */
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
    nvg_note_flush_locked("w");assert(NL==0);
    nvg_note_text("one");nvg_note_trail("n=%llu m=%llu %llu %llu %llu %llu %llu %llu",1,2,3,4,5,6,7,8);
    nvg_note_flush_locked("why");
    assert(NL==3&&!strcmp(L[0],"NVGMetal facade: the 2 calls before (why):"));
    assert(!strcmp(L[1],"NVGMetal facade   one")&&!strcmp(L[2],"NVGMetal facade   n=1 m=2 3 4 5 6 7 8"));
    assert(nvg_note_flushed==2&&nvg_note_ring[0].seq%2==0&&nvg_note_ring[1].seq%2==0);
    nvg_note_flush_locked("again");assert(NL==3);
    NL=0;for(int i=0;i<200;i++){char b[16];sprintf(b,"l%d",i);nvg_note_text(b);}
    nvg_note_flush_locked("x");assert(NL==97&&!strcmp(L[0],"NVGMetal facade: the 96 calls before (x):")&&!strcmp(L[1],"NVGMetal facade   l104")&&!strcmp(L[96],"NVGMetal facade   l199"));
    NL=0;for(int i=0;i<96;i++)nvg_note_text("q");nvg_note_flush_locked("y");assert(NL==97);
    char big[600];memset(big,'a',599);big[599]=0;nvg_note_trail("%llu",5);nvg_note_ring[(nvg_note_head-1)%96].fmt=big;
    NL=0;nvg_note_flush_locked("z");assert(NL==2&&strlen(L[1])==strlen("NVGMetal facade   ")+NVG_NOTE_LINE-1);
    return 0;}
