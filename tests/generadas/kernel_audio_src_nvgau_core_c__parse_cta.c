// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de parse_cta (kernel/audio/src/nvgau_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/audio/src/nvgau_core.c"

static uint8_t b[256]; static struct nvgau_caps c;
static void go(void){ memset(&c,0,sizeof c); parse_cta(b,&c); }
static void reset(int rev,int d,int f){ memset(b,0,sizeof b); b[0]=2; b[1]=rev; b[2]=d; b[3]=f; }
int main(void){
 reset(2,10,0x40); b[4]=0x23; b[5]=1;b[6]=2;b[7]=3; go();
 assert(c.has_cta==1 && c.cta_rev==2 && c.basic_audio==1 && c.sad_count==0);
 reset(1,0,0xbf); go(); assert(c.basic_audio==0 && c.cta_rev==1);
 reset(3,8,0x40); b[4]=0x23; b[5]=1;b[6]=2;b[7]=3; go();
 assert(c.has_cta && c.cta_rev==3 && c.basic_audio==1 && c.sad_count==1 && c.sad[0][0]==1 && c.sad[0][2]==3);
 reset(3,8,0xbf); b[4]=0x23; go(); assert(c.basic_audio==0);
 /* block past end */
 reset(3,7,0); b[4]=0x23; b[5]=1; go(); assert(c.sad_count==0);
 /* d clamps */
 reset(3,0,0); b[4]=0x23; go(); assert(c.sad_count==0);
 reset(3,3,0); b[4]=0x23; go(); assert(c.sad_count==0);
 reset(3,4,0); b[4]=0x20; go(); assert(c.sad_count==0);
 reset(3,200,0); b[4]=0x23; b[5]=9; go(); assert(c.sad_count==1 && c.sad[0][0]==9);
 /* d=200 clamps to 127: a block ending at 127 is taken, ending at 128 not */
 reset(3,200,0); { int i=4; while(i+32<=123){ b[i]=31; i+=32; } /* i=100 */ b[100]=22; b[123]=0x23; b[124]=7; } go(); assert(c.sad_count==1 && c.sad[0][0]==7);
 reset(3,255,0); b[4]=31; b[36]=31; b[68]=31; b[100]=23; b[124]=0x23; b[125]=7; go(); assert(c.sad_count==0);
 /* partial SAD and two blocks */
 reset(3,20,0); b[4]=0x25; b[5]=1;b[8]=4; b[10]=0x23; b[11]=5;b[12]=6;b[13]=7; go();
 assert(c.sad_count==2 && c.sad[0][0]==1 && c.sad[1][0]==5 && c.sad[1][2]==7);
 /* max SAD */
 reset(3,100,0); b[4]=0x20|30; b[35]=0x20|30; for(int i=36;i<66;i++) b[i]=8; go(); assert(c.sad_count==15 && c.sad[14][0]==8);
 /* speaker */
 reset(3,8,0); b[4]=0x83; b[5]=0x4f; go(); assert(c.speaker_alloc==0x4f && !c.is_hdmi);
 reset(3,8,0); b[4]=0x82; b[5]=0x4f; go(); assert(c.speaker_alloc==0);
 /* hdmi */
 #define H(len) reset(3,4+1+(len),0); b[4]=0x60|(len); b[5]=3; b[6]=0x0c; b[7]=0; b[10]=0x80; b[12]=0x80; b[14]=11;
 H(10); go(); assert(c.is_hdmi && c.supports_ai==1 && c.audio_sync==10);
 H(5); go(); assert(c.is_hdmi);
 H(4); go(); assert(!c.is_hdmi);
 H(9); go(); assert(c.is_hdmi && c.audio_sync==0);
 H(10); b[10]=0x7f; go(); assert(c.supports_ai==0);
 H(10); b[12]=0x7f; go(); assert(c.audio_sync==0);
 H(10); b[14]=0; go(); assert(c.audio_sync==0);
 H(10); b[14]=1; go(); assert(c.audio_sync==0);
 H(10); b[14]=251; go(); assert(c.audio_sync==250);
 H(10); b[14]=252; go(); assert(c.audio_sync==0);
 H(10); b[14]=2; go(); assert(c.audio_sync==1);
 H(10); b[5]=4; go(); assert(!c.is_hdmi);
 H(10); b[6]=4; go(); assert(!c.is_hdmi);
 H(10); b[7]=4; go(); assert(!c.is_hdmi);
}
