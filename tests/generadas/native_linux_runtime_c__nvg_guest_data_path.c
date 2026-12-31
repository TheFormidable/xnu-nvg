// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_guest_data_path (native/linux_runtime.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/linux_runtime.c"

int main(void){
    char o[2048];const char*p="/usr/share/nvidia/nvoptix.bin";
    assert(nvg_guest_data_path(NULL,o,sizeof o)==NULL);
    assert(nvg_guest_data_path(p,o,sizeof o)==p);          /* sin directorio */
    assert(nvg_guest_set_data_dir("/opt/d")==0);
    assert(nvg_guest_data_path(p,o,sizeof o)==o&&!strcmp(o,"/opt/d/nvoptix.bin"));
    const char*bad[]={"/usr/share/nvidia/","/usr/share/nvidia/.","/usr/share/nvidia/..","/usr/share/nvidia/a/b","/usr/share/nvidiax","/etc/hosts","nvoptix.bin","/usr/share/nvidia"};
    for(int i=0;i<8;i++)assert(nvg_guest_data_path(bad[i],o,sizeof o)==bad[i]);
    const char*d="/usr/share/nvidia/...";assert(nvg_guest_data_path(d,o,sizeof o)==o&&!strcmp(o,"/opt/d/..."));
    size_t n=strlen("/opt/d/nvoptix.bin");
    assert(nvg_guest_data_path(p,o,n)==p);
    assert(nvg_guest_data_path(p,o,n+1)==o);
    assert(pthread_mutex_trylock(&data_lock)==0);
    return 0;}
