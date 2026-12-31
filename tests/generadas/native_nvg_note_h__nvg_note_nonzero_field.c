// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_note_nonzero_field (native/nvg_note.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/nvg_note.h"

int main(void){
    assert(!nvg_note_nonzero_field("abc"," rc="));
    assert(!nvg_note_nonzero_field("x rc=0"," rc="));assert(!nvg_note_nonzero_field("x rc=000 y=1"," rc="));
    assert(!nvg_note_nonzero_field("x rc=0\n1"," rc="));assert(!nvg_note_nonzero_field("x rc=0,1"," rc="));assert(!nvg_note_nonzero_field("x rc=0;1"," rc="));
    assert(!nvg_note_nonzero_field("x rc="," rc="));
    assert(nvg_note_nonzero_field("x rc=1"," rc="));assert(nvg_note_nonzero_field("x rc=-1 "," rc="));assert(nvg_note_nonzero_field("x rc=01"," rc="));
    assert(nvg_note_nonzero_field("x rc=0 z rc=5"," rc="));assert(nvg_note_nonzero_field(" status=0x0 status=0x1f"," status=0x"));
    assert(!nvg_note_nonzero_field("src=5"," rc="));
    return 0;}
