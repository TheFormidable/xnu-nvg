// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_note_emit (native/nvg_note.h), escrita por Claude */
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
static char vb[8192],r[8192];
static void clr(void){fflush(stderr);setvbuf(stderr,vb,_IOFBF,sizeof vb);memset(vb,0,sizeof vb);}
static int has(const char*s){return memmem(vb,sizeof vb,s,strlen(s))!=0;}
int main(void){
    alarm(8);int save=dup(2);
    FILE*f=fopen("o","w+");nvg_note_emit(f,"abcdef",4);rewind(f);assert(fread(r,1,99,f)==4&&!memcmp(r,"abcd",4));
    int p[2];
    for(int k=0;k<2;k++){
        if(k)assert(!socketpair(AF_UNIX,SOCK_STREAM,0,p));else assert(!pipe(p));
        fcntl(p[0],F_SETFL,O_NONBLOCK);dup2(p[1],2);clr();
        nvg_note_emit(stderr,"pipe-line",9);
        assert(read(p[0],r,sizeof r)==9&&!memcmp(r,"pipe-line",9)&&!has("pipe-line"));
        char big[2000];memset(big,'b',sizeof big);nvg_note_emit(stderr,big,sizeof big);
        assert(read(p[0],r,sizeof r)==PIPE_BUF);
        assert(!pthread_mutex_trylock(&nvg_note_err_mu));nvg_note_emit(stderr,"x",1);assert(read(p[0],r,sizeof r)<0);
        pthread_mutex_unlock(&nvg_note_err_mu);
        fcntl(p[1],F_SETFL,O_NONBLOCK);while(write(p[1],big,512)>0){}while(write(p[1],big,1)>0){}fcntl(p[1],F_SETFL,0);
        nvg_note_emit(stderr,"LOST",4);
        int n,l=0;while((n=read(p[0],r,sizeof r))>0)l=memmem(r,n,"LOST",4)!=0||l;assert(!l);
        nvg_note_emit(stderr,"again",5);assert(read(p[0],r,sizeof r)==5);
    }
    assert(!pipe(p));close(p[0]);dup2(p[1],2);clr();nvg_note_emit(stderr,"hup",3);assert(!has("hup"));
    assert(!pthread_mutex_trylock(&nvg_note_err_mu));pthread_mutex_unlock(&nvg_note_err_mu);
    int fd=open("reg",O_RDWR|O_CREAT,0600);dup2(fd,2);clr();
    assert(!pthread_mutex_trylock(&nvg_note_err_mu));
    nvg_note_emit(stderr,"regfile",7);assert(has("regfile"));
    int nul=open("/dev/null",O_WRONLY);dup2(nul,2);clr();nvg_note_emit(stderr,"chardev",7);assert(has("chardev"));
    close(2);clr();nvg_note_emit(stderr,"nofd",4);assert(has("nofd"));
    dup2(save,2);
    return 0;}
