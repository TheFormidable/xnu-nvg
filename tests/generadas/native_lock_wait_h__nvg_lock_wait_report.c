// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_lock_wait_report (native/lock_wait.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/lock_wait.h"

#include <unistd.h>
static char out[16384];
static void cap(const struct nvg_lock_wait*w){
    fflush(stderr);int s=dup(2);FILE*f=fopen("e.txt","w+");assert(f);dup2(fileno(f),2);nvg_lock_wait_report(w);fflush(stderr);dup2(s,2);
    rewind(f);size_t n=fread(out,1,sizeof out-1,f);out[n]=0;fclose(f);}
int main(void){
    assert(!setenv("NVG_STDERR","1",1));   /* the report is for who asks for the driver's lines */
    static struct nvg_lock_wait w={"vfd"};static char n[48][4];
    w.holds[0].fn="fa";w.holds[0].n=3;w.holds[0].total_ns=7000;w.holds[0].max_ns=5000;
    cap(&w);assert(!out[0]);
    w.waits=2;w.total_ns=9999;w.max_ns=8000;cap(&w);
    assert(!strcmp(out,"NVG_LOCK_WAIT lock=vfd waits=2 total_us=9 max_us=8\nNVG_LOCK_HOLD lock=vfd fn=fa holds_over_1ms=3 total_us=7 max_us=5\n"));
    for(int i=0;i<48;i++){sprintf(n[i],"%d",i);w.holds[i].fn=n[i];}
    cap(&w);int c=0;for(char*p=out;(p=strstr(p,"NVG_LOCK_HOLD"));p++)c++;assert(c==48);
    return 0;}
