// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_ro_memo_has (kernel/accel/kext/nvga_ro_memo.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_ro_memo.h"

int main(void){ struct nvga_ro_memo m={0};
 assert(!nvga_ro_memo_has(&m,5,100));
 m.e[NVGA_RO_MEMO_SLOTS-1].cookie=5; m.e[NVGA_RO_MEMO_SLOTS-1].at=100;
 assert(nvga_ro_memo_has(&m,5,100)==1); assert(nvga_ro_memo_has(&m,5,100+NVGA_RO_MEMO_NS-1)==1);
 assert(nvga_ro_memo_has(&m,5,100+NVGA_RO_MEMO_NS)==0); assert(!nvga_ro_memo_has(&m,6,100));
 m.e[0].cookie=8; m.e[0].at=0; assert(nvga_ro_memo_has(&m,8,1)); return 0;}
