// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de proc_self_fd (native/link_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/link_bridge.c"

#include <assert.h>
int main(void){
 assert(proc_self_fd("/proc/self/fd/0")==0);assert(proc_self_fd("/proc/self/fd/3")==3);assert(proc_self_fd("/proc/self/fd/9")==9);
 assert(proc_self_fd("/proc/self/fd/10")==10);assert(proc_self_fd("/proc/self/fd/123456789")==123456789);
 assert(proc_self_fd("/proc/self/fd/1234567890")==-1);assert(proc_self_fd("/proc/self/fd/")==-1);
 assert(proc_self_fd("/proc/self/fd/01")==-1);assert(proc_self_fd("/proc/self/fd/00")==-1);
 assert(proc_self_fd("/proc/self/fd/-1")==-1);assert(proc_self_fd("/proc/self/fd/1a")==-1);assert(proc_self_fd("/proc/self/fd/a")==-1);
 assert(proc_self_fd("/proc/self/fd/1/")==-1);assert(proc_self_fd("/proc/self/fd/:")==-1);assert(proc_self_fd("/proc/self/fd")==-1);
 assert(proc_self_fd("/proc/self/fe/1")==-1);assert(proc_self_fd("")==-1);return 0;}
