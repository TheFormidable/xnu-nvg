// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_up_claim (metal/reuse-own/nvmtl_up_reap.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_up_reap.h"

#include <assert.h>
int main(void){
 nvmtl_up_fifo f={0}; nvmtl_up_rec a,b;
 nvmtl_up_rec_init(&a,0); nvmtl_up_rec_init(&b,0);
 nvmtl_up_fifo_push(&f,&a); nvmtl_up_fifo_push(&f,&b);
 a.st=NVMTL_UP_BUSY; assert(nvmtl_up_claim(&f,&a)==NVMTL_UP_CLAIM_LEFT); assert(a.orphan==1&&a.linked&&f.n==2&&a.st==NVMTL_UP_BUSY);
 a.st=NVMTL_UP_RELEASED; a.orphan=0; assert(nvmtl_up_claim(&f,&a)==NVMTL_UP_CLAIM_FREE); assert(!a.orphan&&a.linked&&f.n==2);
 assert(nvmtl_up_claim(&f,&b)==NVMTL_UP_CLAIM_FINISH); assert(!b.linked&&f.n==1&&f.tail==&a&&!b.orphan);
 nvmtl_up_rec c; nvmtl_up_rec_init(&c,0); assert(nvmtl_up_claim(&f,&c)==NVMTL_UP_CLAIM_FINISH); assert(f.n==1);
 return 0;}
