// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de setup (native/wsi/nvg_vkredirect.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/wsi/nvg_vkredirect.c"

static void put(const char*n,const char*s){FILE*f=fopen(n,"w");assert(f);fputs(s,f);fclose(f);}
int main(void){
    setup();
    assert(strstr(g_loader,"/libvulkan.1.dylib"));
    assert(!g_env.off&&!g_env.excluded&&!g_env.have_loader);
    assert(g_env.have_manifest==exists(MANIFEST));assert(g_env.have_facade==exists(FACADE));
    put("libvulkan.1.dylib","x");put("OFF","");put("EXCLUDE","foo\n");
    setup();assert(g_env.off==1&&g_env.have_loader==1&&!g_env.excluded);
    put("EXCLUDE","# c\nfoo\nt\n");setup();assert(g_env.excluded==1);
    static char big[6000];memset(big,'a',5000);big[5000]=0;put("EXCLUDE",big);setup();assert(!g_env.excluded);
    return 0;}
