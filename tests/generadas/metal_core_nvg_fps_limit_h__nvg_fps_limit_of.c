// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_fps_limit_of (metal/core/nvg_fps_limit.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_fps_limit.h"

#include <assert.h>
#define F nvg_fps_limit_of
int main(void){
 assert(F(0,"App")==0&&F("","App")==0&&F("60",0)==0&&F("60","")==0&&F("60","Dock")==0&&F("60","WindowServer")==0);
 assert(F("60","App")==60&&F("9","App")==0&&F("1001","App")==0&&F("10","App")==10&&F("1000","App")==1000&&F("abc","App")==0&&F("0","App")==0);
 assert(F("App=60,Otra=144,*=30","App")==60&&F("App=60,Otra=144,*=30","Otra")==144&&F("App=60,Otra=144,*=30","Zed")==30);
 assert(F("App=60","Ap")==0&&F("Ap=60","App")==0&&F("Abc=60","App")==0);
 assert(F("*=30,App=0","App")==0&&F("*=30,App=5","App")==30&&F("App=5","App")==0);
 assert(F("x,App=60","App")==60&&F("x=","App")==0&&F("App=60,","App")==60&&F("*=50,","Z")==50&&F("**=50","Z")==0&&F("x=50","Z")==0);
 assert(F("=50","Z")==0&&F("App,*=40","App")==40);
 return 0;}
