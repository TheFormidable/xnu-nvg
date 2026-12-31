// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvxnu_aspm_plan (kernel/xnu/include/nvxnu_pcie.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/xnu/include/nvxnu_pcie.h"

#define L1 (2u<<10)
static struct nvxnu_aspm_end e,u;static uint32_t a,b;
static void R(void){e=(struct nvxnu_aspm_end){1,7u<<9,L1,0x40};u=(struct nvxnu_aspm_end){1,0,L1,0x80};a=b=9;}
static int P(void){return nvxnu_aspm_plan(&e,&u,&a,&b);}
int main(void){
 R();assert(P()==NVXNU_ASPM_ENABLE&&a==0x42&&b==0x82);
 R();assert(nvxnu_aspm_plan(NULL,&u,&a,&b)==NVXNU_ASPM_NO_CAP);assert(nvxnu_aspm_plan(&e,NULL,&a,&b)==NVXNU_ASPM_NO_CAP);
 e.present=0;assert(P()==NVXNU_ASPM_NO_CAP);R();u.present=0;assert(P()==NVXNU_ASPM_NO_CAP&&a==9&&b==9);
 R();e.lnkcap=1u<<10;assert(P()==NVXNU_ASPM_ENDPOINT_NO_L1);R();u.lnkcap=1u<<10;assert(P()==NVXNU_ASPM_UPSTREAM_NO_L1);
 R();e.lnkcap=3u<<10;u.lnkcap=3u<<10;assert(P()==NVXNU_ASPM_ENABLE);
 R();e.devcap=2u<<9;e.lnkcap|=2u<<15;assert(P()==NVXNU_ASPM_ENABLE);
 R();e.devcap=2u<<9;e.lnkcap|=3u<<15;assert(P()==NVXNU_ASPM_LATENCY&&a==9);
 R();e.devcap=2u<<9;u.lnkcap|=3u<<15;assert(P()==NVXNU_ASPM_LATENCY);
 R();e.devcap=2u<<9;u.lnkcap|=2u<<15;e.lnkcap|=1u<<15;assert(P()==NVXNU_ASPM_ENABLE);
 R();e.lnkcap|=7u<<15;assert(P()==NVXNU_ASPM_ENABLE);
 R();e.devcap=6u<<9;e.lnkcap|=7u<<15;assert(P()==NVXNU_ASPM_LATENCY);
 R();e.lnkctl=2;u.lnkctl=2;assert(P()==NVXNU_ASPM_ALREADY&&a==9&&b==9);
 R();e.lnkctl=2;assert(P()==NVXNU_ASPM_ENABLE&&a==2&&b==0x82);
 R();u.lnkctl=3;assert(P()==NVXNU_ASPM_ENABLE&&a==0x42&&b==3);
 R();e.lnkctl=1;u.lnkctl=1;assert(P()==NVXNU_ASPM_ENABLE&&a==3&&b==3);
 return 0;}
