// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_egl_open (gl/egl/nvg_egl.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gl/egl/nvg_egl.c"

static EGLBoolean mret=1, sret=1, bret=1; static int refuse, miss, lastapi, mc_n, noproc;
static EGLBoolean f_mc(EGLDisplay a, EGLSurface b, EGLSurface c, EGLContext d){mc_n++;return mret;}
static EGLBoolean f_ba(EGLenum a){lastapi=a;return bret;}
static EGLBoolean f_sa(EGLenum a){return sret;}
static EGLDisplay f_pd(EGLenum p, void*n, const EGLAttrib*a){return 0;}
static void *f_gp(const char*n){ if(!strcmp(n,"eglMakeCurrent")) return noproc==1?0:(void*)f_mc; if(!strcmp(n,"eglBindAPI")) return noproc==2?0:(void*)f_ba; return 0;}
static EGLBoolean f_main(uint32_t v, const nvg_egl_api_exports *x, nvg_egl_vendor *ve, nvg_egl_api_imports *im){
 assert(v==NVG_EGL_VENDOR_ABI_VERSION && x==&X && ve); if(refuse) return 0;
 im->getPlatformDisplay = miss==1?0:f_pd; im->getSupportsAPI = miss==2?0:f_sa; im->getProcAddress = miss==3?0:f_gp; return 1;}
int main(void){ char why[128]; nvg_egl *e=(void*)1;
 assert(nvg_egl_open(f_main,0,why,sizeof why)==-1 && why[0]==0);
 assert(nvg_egl_open(0,&e,why,sizeof why)==-1 && e==0 && !strcmp(why,"no __egl_Main"));
 e=(void*)1; assert(nvg_egl_open(0,&e,0,5)==-1 && e==0);
 why[0]='z'; assert(nvg_egl_open(0,&e,why,0)==-1 && why[0]=='z');
 refuse=1; assert(nvg_egl_open(f_main,&e,why,sizeof why)==-1 && !e && !g_one && !strcmp(why,"__egl_Main refused ABI 0.2")); refuse=0;
 for(miss=1;miss<=3;miss++){ assert(nvg_egl_open(f_main,&e,why,sizeof why)==-1 && !e && !g_one && strstr(why,"required import")); } miss=0;
 for(noproc=1;noproc<=2;noproc++){ assert(nvg_egl_open(f_main,&e,why,sizeof why)==-1 && !e && !g_one && strstr(why,"eglMakeCurrent")); } noproc=0;
 why[0]='z'; assert(nvg_egl_open(f_main,&e,why,sizeof why)==0 && e && g_one==e && !why[0]);
 assert(e->make_current==f_mc && e->bind_api==f_ba);
 nvg_egl *e2=(void*)1; assert(nvg_egl_open(f_main,&e2,why,sizeof why)==-1 && !e2 && strstr(why,"already open") && g_one==e);
 return 0;}
