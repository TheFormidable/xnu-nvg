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
    for(int i=0;i<9;i++)assert(nvg_note_worth(y[i]));
    const char*n[]={"ok","FULL","refused","q rc=0 status=0x0","rc","q status=5"};
    for(int i=0;i<6;i++)assert(!nvg_note_worth(n[i]));
    return 0;}
