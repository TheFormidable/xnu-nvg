// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_sparse_page_check (metal/core/nvg_rules.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_rules.c"

int main(void){ struct nvg_check ok=nvg_ok_(), c;
 c=nvg_sparse_page_check(NVG_MTL_SPARSE_PAGE_64); assert(c.verdict==ok.verdict);
 c=nvg_sparse_page_check(NVG_MTL_SPARSE_PAGE_16); assert(c.verdict==NVG_UNSUPPORTED && !strcmp(c.why,"MTLSparsePageSize16: the GMMU binds sparse memory in 64 KiB big pages only"));
 c=nvg_sparse_page_check(NVG_MTL_SPARSE_PAGE_256); assert(c.verdict==NVG_PENDING && !strcmp(c.why,"MTLSparsePageSize256: would be four 64 KiB binds per tile; not implemented yet"));
 c=nvg_sparse_page_check(9999); assert(c.verdict==NVG_INVALID && !strcmp(c.why,"unknown MTLSparsePageSize")); }
