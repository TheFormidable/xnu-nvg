// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de hex (native/fault_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/fault_bridge.c"

int main(void){ char s[1100]; unsigned n=0; memset(s,'#',sizeof s); hex(s,&n,"rip",0x0123456789abcdefull); assert(n==3+3+16+1); assert(!memcmp(s,"rip=0x0123456789abcdef #",24));
 hex(s,&n,"x",0); assert(n==23+21&&!memcmp(s+23,"x=0x0000000000000000 ",21));
 memset(s,'#',sizeof s); n=990; hex(s,&n,"ab",~0ull); assert(n==1000&&!memcmp(s+990,"ab=0xfffff",10)&&s[1000]=='#');
 n=1000; hex(s,&n,"ab",1); assert(n==1000&&s[1000]=='#'); return 0; }
