// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_map_reply_profile_valid (native/rm_root.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/rm_root.h"

int main(void){
    assert(nvg_map_reply_profile_valid(0,0x8000));assert(nvg_map_reply_profile_valid(0x8000,0x8000));
    assert(nvg_map_reply_profile_valid(0x10000,0x8000));assert(!nvg_map_reply_profile_valid(1,0x8000));
    assert(nvg_map_reply_profile_valid(0,0));assert(nvg_map_reply_profile_valid(1,1));
    assert(nvg_map_reply_profile_valid(0x8001,1));assert(nvg_map_reply_profile_valid(0x10000,0));
    assert(!nvg_map_reply_profile_valid(0,1));assert(!nvg_map_reply_profile_valid(1,0));
    assert(!nvg_map_reply_profile_valid(2,2));assert(!nvg_map_reply_profile_valid(5,1));
    assert(!nvg_map_reply_profile_valid(0x18000,0));
    return 0;
}
