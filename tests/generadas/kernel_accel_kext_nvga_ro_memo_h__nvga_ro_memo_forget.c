// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_ro_memo_forget (kernel/accel/kext/nvga_ro_memo.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_ro_memo.h"

int main(void){ struct { struct nvga_ro_memo m; uint64_t g[2]; } w={0}; w.g[0]=5;
 w.m.e[0].cookie=5; w.m.e[0].at=1; w.m.e[1].cookie=6; w.m.e[NVGA_RO_MEMO_SLOTS-1].cookie=5;
 nvga_ro_memo_forget(&w.m,5);
 assert(!w.m.e[0].cookie && !w.m.e[NVGA_RO_MEMO_SLOTS-1].cookie && w.m.e[1].cookie==6 && w.g[0]==5);
 nvga_ro_memo_forget(&w.m,99); assert(w.m.e[1].cookie==6); return 0;}
