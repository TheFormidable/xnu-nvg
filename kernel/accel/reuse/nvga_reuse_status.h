/* SPDX-License-Identifier: GPL-3.0-only
 * The two statuses nvaccel_plane_range.h answers with, as NVGA statuses (include/nvga_abi.h): a plane that is empty or
 * larger than its video memory is a limit, a range that leaves the surface's memory is invalid. In the reference driver they are
 * NVRM_SS_TOO_SMALL and NVRM_SS_BAD_RANGE of nvrm_surfshare_abi.h. */
#pragma once
#include "nvga_abi.h"
#define NVRM_SS_TOO_SMALL NVGA_ST_LIMIT
#define NVRM_SS_BAD_RANGE NVGA_ST_INVALID
