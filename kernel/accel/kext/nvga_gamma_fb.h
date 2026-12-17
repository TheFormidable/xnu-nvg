// NVGA 0.6.46: IOFramebuffer::setGammaTable from a file that sees IOGraphics' header (the family layer that
// nvga_present.cpp builds on only forward-declares IOFramebuffer).
#ifndef NVGA_GAMMA_FB_H
#define NVGA_GAMMA_FB_H
#include <IOKit/IOService.h>
// kIOReturnUnsupported when fb is not an IOFramebuffer; else what setGammaTable returned.
IOReturn nvga_fb_set_gamma(IOService *fb, UInt32 channels, UInt32 entries, UInt32 width, void *data);
#endif
