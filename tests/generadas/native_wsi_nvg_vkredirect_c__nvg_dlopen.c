// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_dlopen (native/wsi/nvg_vkredirect.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/wsi/nvg_vkredirect.c"

static void noop(void){}
int main(void){
    unsetenv("VK_DRIVER_FILES");unsetenv("VK_ICD_FILENAMES");
    const char *z="/usr/lib/libz.dylib";
    void *zh=dlopen(z,RTLD_NOW);assert(zh);
    assert(nvg_dlopen(z,RTLD_NOW)==zh);
    assert(symlink("/Library/Developer/CommandLineTools/usr/lib/libswiftDemangle.dylib","libMoltenVK.dylib")==0);
    char m[PATH_MAX];assert(getcwd(m,sizeof m));strcat(m,"/libMoltenVK.dylib");
    void *mh=dlopen(m,RTLD_NOW);assert(mh);
    pthread_once(&g_once,noop);
    strcpy(g_loader,z);
    assert(nvg_dlopen(m,RTLD_NOW)==mh);assert(!getenv("VK_DRIVER_FILES"));   /* faltan piezas */
    g_env.have_loader=g_env.have_manifest=g_env.have_facade=1;g_env.off=1;
    assert(nvg_dlopen(m,RTLD_NOW)==mh);assert(!getenv("VK_DRIVER_FILES"));
    g_env.off=0;g_env.excluded=1;assert(nvg_dlopen(m,RTLD_NOW)==mh);
    g_env.excluded=0;
    setenv("VK_ICD_FILENAMES","q",1);assert(nvg_dlopen(m,RTLD_NOW)==zh);assert(!getenv("VK_DRIVER_FILES"));
    unsetenv("VK_ICD_FILENAMES");setenv("VK_DRIVER_FILES","mio",1);assert(nvg_dlopen(m,RTLD_NOW)==zh);assert(!strcmp(getenv("VK_DRIVER_FILES"),"mio"));
    unsetenv("VK_DRIVER_FILES");assert(nvg_dlopen(m,RTLD_NOW)==zh);assert(!strcmp(getenv("VK_DRIVER_FILES"),MANIFEST));
    strcpy(g_loader,"/nonexist/x.dylib");assert(!nvg_dlopen(m,RTLD_NOW));
    return 0;}
