// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_pg_plan (metal/reuse-own/nvmtl_plane_group.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_plane_group.h"

#define A NVMTL_PG_ALONE
#define L NVMTL_PG_LEAD
static void t(nvmtl_pg_item *it,int n,int g,const int *e){ int r[12]; for(int i=0;i<12;i++) r[i]=99; assert(nvmtl_pg_plan(it,n,r)==g); for(int i=0;i<n;i++) assert(r[i]==e[i]); assert(r[n]==99); }
int main(void){
 { nvmtl_pg_item i[]={{1,10,0,2,1},{2,30,0,2,1},{1,11,1,2,1},{2,31,1,2,1},{0,5,0,2,1}}; int e[]={2,3,L,L,A}; t(i,5,2,e); }
 { nvmtl_pg_item i[]={{1,10,0,2,1},{1,11,1,2,1},{1,10,0,2,1}}; int e[]={2,2,L}; t(i,3,1,e); }
 { nvmtl_pg_item i[]={{0,10,0,2,1},{0,11,1,2,1}}; int e[]={A,A}; t(i,2,0,e); }
 { nvmtl_pg_item i[]={{1,10,0,1,1},{1,11,0,1,1}}; int e[]={A,A}; t(i,2,0,e); }
 { nvmtl_pg_item i[]={{1,10,0,2,1},{1,10,0,2,1}}; int e[]={A,A}; t(i,2,0,e); }
 int e[]={A,A,A};
 { nvmtl_pg_item i[]={{1,10,0,2,1},{1,11,1,2,1},{1,12,0,2,1}}; t(i,3,0,e); }
 { nvmtl_pg_item i[]={{1,10,0,2,1},{1,11,1,2,1},{1,10,0,2,0}}; t(i,3,0,e); }
 { nvmtl_pg_item i[]={{1,10,0,2,1},{1,11,1,2,1},{1,10,0,3,1}}; t(i,3,0,e); }
 { nvmtl_pg_item i[]={{1,10,0,8,1},{1,11,1,8,1},{1,12,4,8,1}}; t(i,3,0,e); }
 { nvmtl_pg_item i[]={{1,10,0,2,1},{1,11,1,2,1},{1,12,2,2,1}}; t(i,3,0,e); }
 { nvmtl_pg_item i[]={{1,10,0,2,1},{1,11,1,2,1},{1,0,0,2,1}}; t(i,3,0,e); }
 { nvmtl_pg_item i[]={{1,10,0,4,1},{1,11,1,4,1},{1,12,2,4,1},{1,13,3,4,1}}; int x[]={3,3,3,L}; t(i,4,1,x); }
 { nvmtl_pg_item i[]={{1,10,0,2,1},{1,11,1,2,1},{2,5,0,2,1}}; int x[]={1,L,A}; t(i,3,1,x); }
 return 0; }
