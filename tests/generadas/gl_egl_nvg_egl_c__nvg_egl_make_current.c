// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_egl_make_current (gl/egl/nvg_egl.c), escrita por Claude */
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
int main(void){ nvg_egl *e; assert(nvg_egl_open(f_main,&e,0,0)==0); void *d=(void*)1,*a=(void*)2,*b=(void*)3,*c=(void*)4;
 assert(nvg_egl_make_current(0,d,a,b,c)==0 && mc_n==0);
 mret=0; assert(nvg_egl_make_current(e,d,a,b,c)==0 && T.ctx==0 && T.cur==0); mret=1;
 assert(nvg_egl_make_current(e,d,a,b,c)==1 && T.cur==e && T.dpy==d && T.draw==a && T.read==b && T.ctx==c);
 mret=0; assert(nvg_egl_make_current(e,0,0,0,0)==0 && T.cur==e && T.ctx==c); mret=1;
 assert(nvg_egl_make_current(e,d,a,b,0)==1 && !T.cur && !T.dpy && !T.draw && !T.read && !T.ctx);
 return 0;}
