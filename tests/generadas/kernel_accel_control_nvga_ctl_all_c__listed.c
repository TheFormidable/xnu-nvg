// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de listed (kernel/accel/control/nvga_ctl_all.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/control/nvga_ctl_all.c"

int main(void){ assert(!listed(0,"a")); assert(!listed("","a")); assert(listed("a","a")); assert(listed("x,a","a")); assert(listed("a,x","a"));
 assert(listed("x,abc,y","abc")); assert(!listed("ab","a")); assert(!listed("a","ab")); assert(!listed("x,y","a")); assert(!listed("abd","abc")); assert(!listed("x,ab","a")); return 0;}
