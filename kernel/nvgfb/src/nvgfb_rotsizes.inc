/* Offers or withdraws the turned raster in the display's attributes (docs/reescritura/nvgfb_rotsizes.md).
 * Derived from nullmoth/nvidia-macos-driver kexts/NVRMFB/fb/nvrm-fb.cpp; moved here unchanged to be rewritten whole.
 * Copyright (C) 2026 NullMoth Systems and contributors. SPDX-License-Identifier: GPL-3.0-only */
static bool nvgfb_rot_sizes(IORegistryEntry *disp, unsigned xform, UInt32 w, UInt32 h, bool *ours)
{
    const bool want = (xform & 1u) && w && h;   /* kIOFBSwapAxes */
    OSObject *ao = disp->copyProperty("IODisplayAttributes");
    OSDictionary *attrs = OSDynamicCast(OSDictionary, ao);
    if (!attrs) { if (ao) ao->release(); return false; }
    const bool have = attrs->getObject("scale-resolutions") != nullptr;
    if (!want && (!have || !*ours)) { attrs->release(); return true; }
    OSDictionary *d = OSDictionary::withDictionary(attrs);
    attrs->release();
    if (!d) return false;
    if (!want) d->removeObject("scale-resolutions");
    else {
        /* entry: width, height, flags, 0, mode flags, big endian (the layout of a display override's scale-resolutions) */
        const UInt32 e[5] = { OSSwapHostToBigInt32(w), OSSwapHostToBigInt32(h), OSSwapHostToBigInt32(0x3), 0,
                              OSSwapHostToBigInt32(kDisplayModeValidForMirroringFlag) };
        OSData *od = OSData::withBytes(e, sizeof e);
        OSArray *a = od ? OSArray::withObjects((const OSObject **)&od, 1) : nullptr;
        if (od) od->release();
        if (!a) { d->release(); return false; }
        d->setObject("scale-resolutions", a);
        a->release();
    }
    *ours = want;
    disp->setProperty("IODisplayAttributes", d);
    d->release();
    FBLOG("rotation 0x%x: scale-resolutions %s (%ux%u) on %s", xform, want ? "offered" : "withdrawn", w, h, disp->getName());
    return true;
}
