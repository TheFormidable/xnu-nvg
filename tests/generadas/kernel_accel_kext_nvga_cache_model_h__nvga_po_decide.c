// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_po_decide (kernel/accel/kext/nvga_cache_model.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_cache_model.h"

struct F{int sys,same,ready,lk,pl,pu,nl,nul,ready_at,sys_at,gone_at,pauses; uint64_t t,step; nvga_copy_timeline*c; int iss_pause,iss_lock,sys_on_ready;};
static int f_ready(void*x){struct F*f=x; assert(f->lk); int r=f->ready||(f->ready_at&&f->pauses>=f->ready_at); if(r&&f->sys_on_ready)f->sys=1; return r;}
static int f_sys(void*x){struct F*f=x; assert(f->lk); return f->sys;}
static int f_same(void*x){struct F*f=x; assert(f->lk); return !(f->gone_at&&f->pauses>=f->gone_at);}
static void f_unlock(void*x){struct F*f=x; assert(f->lk); f->lk=0; f->nul++;}
static void f_lock(void*x){struct F*f=x; assert(!f->lk); f->lk=1; f->nl++; if(f->iss_lock&&f->pauses==f->ready_at){nvga_copy_ticket_complete(f->c,nvga_copy_ticket_issue(f->c)); f->sys=1;}}
static void f_pause(void*x,int l){struct F*f=x; assert(l==f->lk); f->pauses++; assert(f->pauses<100000); if(l)f->pl++; else f->pu++; f->t+=f->step;
 if(f->iss_pause&&f->pauses==f->ready_at){nvga_copy_ticket_complete(f->c,nvga_copy_ticket_issue(f->c)); f->sys=1;}}
static uint64_t f_now(void*x){return ((struct F*)x)->t;}
static nvga_copy_timeline C; static struct nvga_po_stats S; static struct F f;
static struct nvga_po_ops O={&f,f_ready,f_sys,f_same,f_unlock,f_lock,f_pause,f_now};
static void rs(void){memset(&f,0,sizeof f); memset(&S,0,sizeof S); memset(&C,0,sizeof C); f.lk=1; f.t=5000000000ull; f.step=1000000; f.c=&C;}
static enum nvga_po_path go(int may,int pin){enum nvga_po_path r=nvga_po_decide(&O,&C,may,pin,&S); assert(f.lk); return r;}
int main(void){
 rs(); f.sys=1; assert(go(1,0)==NVGA_PO_NOTHING && S.runs==1 && S.nothing==1 && !f.pauses);
 rs(); f.ready=1; assert(go(1,0)==NVGA_PO_COPY && S.runs==1 && !f.pauses && !S.unlocked_waits && !S.nothing);
 rs(); f.ready_at=3; assert(go(0,1)==NVGA_PO_COPY && S.locked_pinned==1 && !S.locked_not_owner && f.pl==3 && !f.nul && !S.timeouts_locked);
 rs(); f.ready_at=3; f.sys_on_ready=1; assert(go(0,0)==NVGA_PO_NOTHING && S.locked_not_owner==1 && !S.locked_pinned);
 rs(); assert(go(0,0)==NVGA_PO_FORCED && S.timeouts_locked==1 && f.pl==100 && !S.timeouts_unlocked);
 rs(); f.ready_at=100000; { f.sys=0; } assert(go(0,0)==NVGA_PO_FORCED);
 rs(); f.ready_at=3; assert(go(1,0)==NVGA_PO_COPY && S.unlocked_waits==1 && f.pu==3 && f.nul==3 && f.nl==3 && S.max_unlocked_wait_ns==3000000 && !S.recopied && !S.already && !S.changed && !S.timeouts_unlocked);
 rs(); f.ready_at=3; S.max_unlocked_wait_ns=1000000000000ull; assert(go(1,0)==NVGA_PO_COPY && S.max_unlocked_wait_ns==1000000000000ull);
 rs(); assert(go(1,0)==NVGA_PO_FORCED && f.pu==2000 && S.timeouts_unlocked==1 && S.max_unlocked_wait_ns==2000000000ull && !S.timeouts_locked);
 rs(); f.gone_at=4; assert(go(1,0)==NVGA_PO_GONE && S.changed==1 && f.pu==4 && !S.timeouts_unlocked);
 rs(); f.ready_at=2; f.iss_lock=1; assert(go(1,0)==NVGA_PO_DONE_BY_OTHER && S.already==1 && !S.recopied);
 rs(); f.ready_at=2; f.iss_pause=1; assert(go(1,0)==NVGA_PO_COPY && S.recopied==1 && !S.already);
 rs(); f.ready_at=2; f.sys_on_ready=1; assert(go(1,0)==NVGA_PO_DONE_BY_OTHER && S.already==1);
 /* copia antigua, anterior a la llamada */
 rs(); nvga_copy_ticket_complete(&C,nvga_copy_ticket_issue(&C)); f.ready_at=2; assert(go(1,0)==NVGA_PO_COPY && !S.recopied);
 return 0;}
