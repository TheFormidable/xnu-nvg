/* SPDX-License-Identifier: GPL-3.0-only
 * Provenance: NVGA A8 (2508c38b:docs/historico/diseno/NVGA-A8-sala-limpia.md), written from the clean-room specification only.
 *
 * The IOKit results that NVGA's pure C cores of A8 answer with (nvga_fam_pixconv, nvga_fam_rmc). The specification
 * names an exact IOReturn for every refusal of these paths (spec 02 §2, 08 §4.3), and the kext returns it unchanged,
 * so the cores speak IOReturn too. They are plain C with no Apple header (host tests), hence the numbers here: Apple's
 * own values (IOKit/IOReturn.h, iokit_common_err(n) = 0xe0000000 | n). The kext layer checks each one against the SDK
 * with a static_assert (nvga_fam_rmc_kext.cpp).
 */
#ifndef NVGA_FAM_IORETURN_H
#define NVGA_FAM_IORETURN_H
#include <stdint.h>

#define NVGA_IOR_SUCCESS        0u
#define NVGA_IOR_NO_MEMORY      0xe00002bdu   /* kIOReturnNoMemory      */
#define NVGA_IOR_NO_RESOURCES   0xe00002beu   /* kIOReturnNoResources   */
#define NVGA_IOR_BAD_ARGUMENT   0xe00002c2u   /* kIOReturnBadArgument   */
#define NVGA_IOR_UNSUPPORTED    0xe00002c7u   /* kIOReturnUnsupported   */
#define NVGA_IOR_VM_ERROR       0xe00002c8u   /* kIOReturnVMError       */
#define NVGA_IOR_INTERNAL_ERROR 0xe00002c9u   /* kIOReturnInternalError */
#define NVGA_IOR_NOT_READY      0xe00002d8u   /* kIOReturnNotReady      */
#define NVGA_IOR_NOT_ATTACHED   0xe00002d9u   /* kIOReturnNotAttached   */
#define NVGA_IOR_OVERRUN        0xe00002e8u   /* kIOReturnOverrun       */

#endif
