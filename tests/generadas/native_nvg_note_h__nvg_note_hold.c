// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_note_hold (native/nvg_note.h), escrita por Claude */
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
static struct nvg_note_slot s;static atomic_int got;
static void*th(void*a){nvg_note_hold(&s);got=1;return 0;}
int main(void){
    alarm(5);s.seq=4;nvg_note_hold(&s);assert(s.seq==5);
    pthread_t t;pthread_create(&t,0,th,0);usleep(50000);assert(!got&&s.seq==5);
    atomic_fetch_add(&s.seq,1);pthread_join(t,0);assert(got&&s.seq==7);
    return 0;}
