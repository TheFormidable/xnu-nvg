/*
 * Con los ejes intercambiados, ofrece el raster nativo como resolución escalada (docs/reescritura/nvgfb_rotsizes.md).
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 TheFormidable
 */
static bool nvgfb_rot_sizes(IORegistryEntry *disp, unsigned xform, UInt32 w, UInt32 h, bool *ours)
{
    static const char attributes[] = "IODisplayAttributes", sizes[] = "scale-resolutions";
    const bool wanted = (xform & 1) && w && h;
    OSObject *property = disp->copyProperty(attributes);
    OSDictionary *current = OSDynamicCast(OSDictionary, property);
    bool done = current && !wanted && (!current->getObject(sizes) || !*ours);   /* nada nuestro que retirar */

    if (current && !done) {
        OSDictionary *next = OSDictionary::withDictionary(current);
        OSData *entry = nullptr;
        OSArray *list = nullptr;
        if (next && wanted) {
            /* una entrada de scale-resolutions, como en un override de pantalla */
            const UInt32 words[5] = { OSSwapHostToBigInt32(w), OSSwapHostToBigInt32(h), OSSwapHostToBigInt32(3), 0,
                                      OSSwapHostToBigInt32(kDisplayModeValidForMirroringFlag) };
            entry = OSData::withBytes(words, sizeof words);
            if (entry) {
                const OSObject *items[] = { entry };
                list = OSArray::withObjects(items, 1);
            }
        }
        if (next && (!wanted || list)) {
            if (wanted)
                next->setObject(sizes, list);
            else
                next->removeObject(sizes);
            disp->setProperty(attributes, next);
            *ours = wanted;
            FBLOG("rotation 0x%x: %s scale resolution %ux%u on %s", xform, wanted ? "added" : "removed", (unsigned)w,
                  (unsigned)h, disp->getName());
            done = true;
        }
        if (list) list->release();
        if (entry) entry->release();
        if (next) next->release();
    }
    if (property) property->release();
    return done;
}
