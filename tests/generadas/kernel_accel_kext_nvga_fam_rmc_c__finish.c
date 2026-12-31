// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de finish (kernel/accel/kext/nvga_fam_rmc.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_fam_rmc.c"

static int lk, locks, wakes;
static void L(void*c){assert(!lk);lk=1;locks++;} static void U(void*c){assert(lk);lk=0;} static void Wk(void*c){assert(lk);wakes++;}
int main(void){ struct nvga_rmc s; nvga_rmc_init(&s); struct nvga_rmc_ops o={0}; o.lock=L;o.unlock=U;o.wake=Wk;
 s.inflight=4;
 assert(finish(&s,&o,&s.st.no_rm,7)==7); assert(s.st.no_rm==1 && s.inflight==3 && s.st.last_rm_status==0 && !wakes && !lk && locks==1);
 assert(finish(&s,&o,&s.st.rm_refused,9)==9); assert(s.st.rm_refused==1 && s.st.last_rm_status==9);
 assert(finish(&s,&o,0,3)==3); assert(s.st.last_rm_status==9 && s.inflight==1);
 s.closing=1; finish(&s,&o,&s.st.opened,0); assert(wakes==1 && s.inflight==0 && s.st.opened==1 && !lk);
 return 0;}
