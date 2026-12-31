// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_rand (native/random_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/random_bridge.c"

int main(void){
    assert(nvg_rand()==1804289383);assert(nvg_rand()==846930886);assert(nvg_rand()==1681692777);
    nvg_srand(1);assert(nvg_rand()==1804289383);
    nvg_srand(7);int a=nvg_rand(),b=nvg_rand();nvg_srand(7);assert(nvg_rand()==a&&nvg_rand()==b&&a!=b);
    return 0;
}
