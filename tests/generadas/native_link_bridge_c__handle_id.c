// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de handle_id (native/link_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/link_bridge.c"

#include <assert.h>
int main(void){assert(handle_id(NULL)==0);assert(handle_id(&main_refs)==0);
 main_refs=1;assert(handle_id(&main_refs)==0);worker_scope=1;assert(handle_id(&main_refs)==MAIN_ID);main_refs=0;assert(handle_id(&main_refs)==0);
 for(unsigned i=1;i<=MODULES;i++){assert(handle_id(&modules[i])==0);modules[i].refs=1;assert(handle_id(&modules[i])==i);}
 modules[0].refs=1;assert(handle_id(&modules[0])==0);assert(handle_id((void*)1)==0);return 0;}
