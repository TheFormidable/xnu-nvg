/* SPDX-License-Identifier: Apache-2.0
 * NVGGL (gl/zink): Mesa's Zink includes these MoltenVK headers on macOS. NVGGL runs Zink on NVIDIA's proprietary
 * Vulkan ICD, not on MoltenVK, so this shim only brings in the Khronos headers. MVK_VERSION stays undefined: every
 * MoltenVK-specific path of Zink is under #if defined(MVK_VERSION) and compiles out. Written for xnu-nvg, nothing
 * copied from MoltenVK. */
#ifndef NVG_MVK_SHIM_VULKAN_H
#define NVG_MVK_SHIM_VULKAN_H
#include <vulkan/vulkan.h>
#endif
