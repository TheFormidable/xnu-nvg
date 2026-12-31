// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvxnu_pat_type_name (kernel/xnu/include/nvxnu_pat.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/xnu/include/nvxnu_pat.h"

int main(void){
#define T(v,s) assert(!strcmp(nvxnu_pat_type_name(v),s))
 T(0,"UC");T(1,"WC");T(4,"WT");T(5,"WP");T(6,"WB");T(7,"UC-");T(2,"reserved");T(3,"reserved");T(8,"reserved");T(100,"reserved"); }
