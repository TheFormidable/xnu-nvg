// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_egl_bind_api (gl/egl/nvg_egl.c), escrita por Claude */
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
int main(void){ nvg_egl *e; assert(nvg_egl_open(f_main,&e,0,0)==0);
 assert(nvg_egl_bind_api(0,5)==0);
 T.api=1; sret=0; lastapi=0; assert(nvg_egl_bind_api(e,7)==0 && T.api==1 && lastapi==0); sret=1;
 bret=0; assert(nvg_egl_bind_api(e,7)==0 && T.api==1 && lastapi==7); bret=1;
 assert(nvg_egl_bind_api(e,9)==1 && T.api==9);
 return 0;}
