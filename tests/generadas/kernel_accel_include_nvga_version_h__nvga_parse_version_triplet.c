// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_parse_version_triplet (kernel/accel/include/nvga_version.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/include/nvga_version.h"

static int ok(const char*s){uint32_t o[3];return nvga_parse_version_triplet(s,o);}
int main(void){ uint32_t o[3]; assert(!nvga_parse_version_triplet(0,o)); assert(!nvga_parse_version_triplet("1.2.3",0));
 assert(nvga_parse_version_triplet("620.70.06",o)==1 && o[0]==620 && o[1]==70 && o[2]==6);
 assert(nvga_parse_version_triplet("0.9.10",o) && o[0]==0 && o[1]==9 && o[2]==10);
 assert(nvga_parse_version_triplet("4294967295.4294967290.4294967295",o) && o[0]==4294967295u && o[1]==4294967290u);
 assert(!ok("4294967296.0.0")); assert(!ok("42949672950.0.0")); assert(!ok("0.0.4294967300"));
 assert(!ok("")); assert(!ok("1.2")); assert(!ok("1.2.3.4")); assert(!ok("1.2.3 ")); assert(!ok("a.2.3")); assert(!ok("1..3")); assert(!ok("1-2-3")); assert(!ok("1.2-3")); assert(!ok("/.1.1")); assert(!ok(":.1.1")); return 0;}
