// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_guest_set_data_dir (native/linux_runtime.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/linux_runtime.c"

int main(void){
 assert(nvg_guest_set_data_dir(NULL)==22 && nvg_guest_set_data_dir("")==22 && nvg_guest_set_data_dir("a/b")==22 && !data_dir[0]);
 static char l[2000]; l[0]='/'; memset(l+1,'a',1023); assert(nvg_guest_set_data_dir(l)==22 && !data_dir[0]);
 l[1023]=0; assert(nvg_guest_set_data_dir(l)==0 && !strcmp(data_dir,l));
 assert(nvg_guest_set_data_dir("/opt/x")==0 && !strcmp(data_dir,"/opt/x"));
 assert(nvg_guest_set_data_dir("rel")==22 && !strcmp(data_dir,"/opt/x"));
 return 0;}
