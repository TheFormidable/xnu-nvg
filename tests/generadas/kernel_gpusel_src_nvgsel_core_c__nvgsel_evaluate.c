// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvgsel_evaluate (kernel/gpusel/src/nvgsel_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/gpusel/src/nvgsel_core.c"


#define G(loc,boot,heads,integ,on) ((struct nvgsel_gpu){.pci_loc=loc,.boot_display=boot,.heads_connected=heads,.integrated=integ,.online=on,.id=loc})
int main(void){
 struct nvgsel_state st; struct nvgsel_result r; struct nvgsel_gpu g[10];
 memset(g,0,sizeof g);
 nvgsel_state_init(&st);
 memset(&r,0xaa,sizeof r);
 nvgsel_evaluate(&st,g,0,NULL,&r); assert(r.primary==-1&&r.why==NVGSEL_WHY_NONE&&r.n==0&&st.primary_pci==NVGSEL_NO_FORCE);
 /* offline only */
 g[0]=G(1,0,0,0,0); st.primary_pci=5;
 nvgsel_evaluate(&st,g,1,NULL,&r); assert(r.primary==-1&&r.why==NVGSEL_WHY_NONE&&st.primary_pci==NVGSEL_NO_FORCE&&r.order[0]==0&&r.headless[0]==1);
 nvgsel_evaluate(NULL,g,1,NULL,&r); assert(r.primary==-1);
 /* clamp */
 for(int i=0;i<10;i++) g[i]=G(20-i,0,0,0,1);
 nvgsel_evaluate(NULL,g,10,NULL,&r); assert(r.n==8&&r.primary==7&&r.why==NVGSEL_WHY_LOWEST_LOC);
 g[0]=G(9,0,0,0,1); nvgsel_evaluate(NULL,g,1,NULL,&r); assert(r.primary==0&&r.why==NVGSEL_WHY_ONLY);
 /* order: offline last, sorted within groups */
 g[0]=G(1,1,5,0,0); g[1]=G(5,0,0,0,1); g[2]=G(3,0,0,0,1); g[3]=G(4,0,1,1,1); g[4]=G(2,0,0,0,0);
 nvgsel_evaluate(NULL,g,5,NULL,&r);
 assert(r.primary==3&&r.why==NVGSEL_WHY_MOST_HEADS);
 assert(r.order[0]==3&&r.order[1]==2&&r.order[2]==1&&r.order[3]==0&&r.order[4]==4);
 assert(r.headless[0]==0&&r.headless[1]==1&&r.headless[3]==0&&r.low_power[3]==1&&r.low_power[1]==0);
 /* forced */
 struct nvgsel_policy p={5,0}; st.challenger_n=2; st.challenger_pci=3; st.primary_pci=NVGSEL_NO_FORCE;
 nvgsel_evaluate(&st,g,5,&p,&r); assert(r.primary==1&&r.why==NVGSEL_WHY_FORCED&&st.primary_pci==5&&st.challenger_n==0&&st.challenger_pci==NVGSEL_NO_FORCE);
 nvgsel_evaluate(NULL,g,5,&p,&r); assert(r.primary==1);
 p.forced_pci=1; nvgsel_evaluate(NULL,g,5,&p,&r); assert(r.primary==3); /* offline forced */
 /* hysteresis */
 g[0]=G(1,0,1,0,1); g[1]=G(2,0,2,0,1); g[2]=G(3,0,3,0,1);
 nvgsel_state_init(&st); st.primary_pci=1;
 nvgsel_evaluate(&st,g,2,NULL,&r); assert(r.primary==0&&r.why==NVGSEL_WHY_KEPT&&st.challenger_n==1&&st.challenger_pci==2&&st.primary_pci==1);
 nvgsel_evaluate(&st,g,2,NULL,&r); assert(r.primary==0&&st.challenger_n==2);
 /* different challenger restarts */
 nvgsel_evaluate(&st,g,3,NULL,&r); assert(r.primary==0&&st.challenger_n==1&&st.challenger_pci==3);
 nvgsel_evaluate(&st,g,3,NULL,&r); assert(r.primary==0);
 nvgsel_evaluate(&st,g,3,NULL,&r); assert(r.primary==2&&r.why==NVGSEL_WHY_MOST_HEADS&&st.primary_pci==3&&st.challenger_n==0&&st.challenger_pci==NVGSEL_NO_FORCE&&r.order[0]==2);
 /* primary stays best: reset */
 st.challenger_n=2; st.challenger_pci=2;
 nvgsel_evaluate(&st,g,3,NULL,&r); assert(r.primary==2&&st.challenger_n==0&&st.challenger_pci==NVGSEL_NO_FORCE);
 /* recovery */
 g[0]=G(1,0,0,0,1); g[1]=G(2,0,2,0,1); st.primary_pci=1; st.challenger_n=2; st.challenger_pci=2;
 nvgsel_evaluate(&st,g,2,NULL,&r); assert(r.primary==1&&r.why==NVGSEL_WHY_RECOVERY&&st.challenger_n==0&&st.challenger_pci==NVGSEL_NO_FORCE&&st.primary_pci==2);
 /* both dark: not recovery */
 g[1]=G(2,1,0,0,1); st.primary_pci=1;
 nvgsel_evaluate(&st,g,2,NULL,&r); assert(r.primary==0&&r.why==NVGSEL_WHY_KEPT);
 /* primary lit, pick lit: not recovery */
 g[0]=G(1,0,1,0,1); g[1]=G(2,1,1,0,1); nvgsel_state_init(&st); st.primary_pci=1;
 nvgsel_evaluate(&st,g,2,NULL,&r); assert(r.primary==0&&r.why==NVGSEL_WHY_KEPT);
 g[0]=G(1,0,0,0,1); g[1]=G(2,0,2,0,1); p.forced_pci=1; nvgsel_state_init(&st);
 nvgsel_evaluate(&st,g,2,&p,&r); assert(r.primary==0&&r.why==NVGSEL_WHY_FORCED&&st.primary_pci==1&&r.order[0]==0&&r.order[1]==1);
 return 0;}
