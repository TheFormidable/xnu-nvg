// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_root_fan_helper (native/nvg_root.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/nvg_root.h"

static const char *bad;static struct stat bs;static int badrc;
static int fl(const char *p,struct stat *s){
    memset(s,0,sizeof *s);s->st_mode=strcmp(p,NVG_ROOT_FAN_EXE)?(S_IFDIR|0755):(S_IFREG|0755);
    if(bad&&!strcmp(p,bad)){*s=bs;return badrc;}
    return 0;
}
static int go(void){return nvg_root_fan_helper(NVG_ROOT_FAN_EXE,1,fl);}
int main(void){
    assert(go()==1);
    assert(nvg_root_fan_helper(NVG_ROOT_FAN_EXE,0,fl)==0);
    assert(nvg_root_fan_helper(NVG_ROOT_FAN_EXE,2,fl)==0);
    assert(nvg_root_fan_helper("/usr/bin/x",1,fl)==0);
    const char *all[]={"/","/Library","/Library/PrivilegedHelperTools",NVG_ROOT_FAN_DIR,NVG_ROOT_FAN_DIR "/build",NVG_ROOT_FAN_DIR "/vendor-local",NVG_ROOT_FAN_EXE};
    for(int i=0;i<7;i++){
        int isf=i==6;bad=all[i];
        mode_t good=(isf?S_IFREG:S_IFDIR)|0755;
        memset(&bs,0,sizeof bs);bs.st_mode=good;badrc=0;assert(go()==1);
        badrc=-1;assert(go()==0);badrc=0;
        bs.st_uid=501;assert(go()==0);bs.st_uid=0;
        bs.st_mode=good|020;assert(go()==0);
        bs.st_mode=good|002;assert(go()==0);
        bs.st_mode=(isf?S_IFDIR:S_IFREG)|0755;assert(go()==0);
        bs.st_mode=S_IFLNK|0755;assert(go()==0);
    }
    return 0;
}
