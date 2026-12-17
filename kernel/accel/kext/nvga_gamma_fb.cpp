// NVGA 0.6.46: see nvga_gamma_fb.h. Kept apart so IOGraphics' IOFramebuffer.h never meets the generated family layer.
#include "nvga_gamma_fb.h"
#include <IOKit/graphics/IOFramebuffer.h>

IOReturn nvga_fb_set_gamma(IOService *fb, UInt32 channels, UInt32 entries, UInt32 width, void *data)
{
    IOFramebuffer *f = OSDynamicCast(IOFramebuffer, fb);
    return f ? f->setGammaTable(channels, entries, width, data) : kIOReturnUnsupported;
}
