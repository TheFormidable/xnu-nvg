// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_note_worth (native/nvg_note.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/nvg_note.h"

int main(void){
    const char*y[]={"a REFUSED","UNCERTAIN","HEAP_FULL","UNTRACKED","PINNED","x FAILED y","SPILLED","q rc=2","q status=0x51"};
    for(int i=0;i<9;i++)assert(nvg_note_worth(y[i])==2);   /* a refusal */
    const char*m[]={"refused","NVG_VFD_CHAR_NODE MISMATCH","open UNKNOWN","NVG_HEAP_FREE_UNBOUND","x ROOT_GONE y"};
    for(int i=0;i<5;i++)assert(nvg_note_worth(m[i])==1);   /* not as expected, without being a refusal */
    const char*n[]={"ok","FULL","q rc=0 status=0x0","rc","q status=5"};
    for(int i=0;i<5;i++)assert(!nvg_note_worth(n[i]));
    return 0;}
