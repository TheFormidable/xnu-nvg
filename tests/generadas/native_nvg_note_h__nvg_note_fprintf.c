// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_note_fprintf (native/nvg_note.h), escrita por Claude */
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
#include <errno.h>
static char r[8192];
int main(void){
    alarm(8);
    FILE*f=fopen("o","w+");char big[3000];memset(big,'c',2999);big[2999]=0;
    assert(nvg_note_fprintf(f,"v=%d REFUSED\n",5)==12);assert(nvg_note_head==0&&NL==0);
    assert(nvg_note_fprintf(f,"%s",big)==2999);rewind(f);assert(fread(r,1,sizeof r,f)==12+2999&&!memcmp(r,"v=5 REFUSED\n",12));
    int fd=open("err",O_RDWR|O_CREAT,0600),save=dup(2);dup2(fd,2);
    assert(nvg_note_fprintf(stderr,"%ls",L"\x100")<0&&NL==0&&nvg_note_head==0);
    assert(nvg_note_fprintf(stderr,"fine %d\n",1)==7);assert(NL==0&&!strcmp(nvg_note_ring[0].text,"fine 1"));
    assert(nvg_note_fprintf(stderr,"")==0&&nvg_note_head==2);
    assert(nvg_note_fprintf(stderr,"A FAILED\n")==9);
    assert(NL==4&&!strcmp(L[1],"NVGMetal facade   fine 1")&&!strcmp(L[3],"NVGMetal facade #1: A FAILED")&&nvg_note_seen==1);
    off_t at=lseek(fd,0,SEEK_END);assert(nvg_note_fprintf(stderr,"%s",big)>0);fflush(stderr);assert(lseek(fd,0,SEEK_END)-at==1023);
    nvg_note_flushed=nvg_note_head;
    unsigned in[]={255,256,512,300};int want[]={1,1,1,0};
    for(int i=0;i<4;i++){NL=0;nvg_note_seen=in[i];nvg_note_fprintf(stderr,"REFUSED\n");assert(NL==want[i]&&nvg_note_seen==in[i]+1);
        if(want[i]){char e[64];sprintf(e,"NVGMetal facade #%u: REFUSED",in[i]+1);assert(!strcmp(L[0],e));}}
    assert(pthread_mutex_trylock(&nvg_note_mu)==0);
    dup2(save,2);
    return 0;}
