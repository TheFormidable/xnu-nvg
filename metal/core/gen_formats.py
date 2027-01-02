#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Generate metal/core/nvg_format_table.h: every Metal pixel format NVGMetal knows, its VkFormat on the proprietary
driver and the optimal-tiling features measured on the RTX 5050. Those features only stand in until a device exists:
nvg_device.c then takes every format's features from the driver of the GPU in use (nvg_format_from_driver), so the
table never decides for a GTX 16, RTX 20, 30 or 40.

  python3 -I metal/core/gen_formats.py [--vulkan-header /usr/include/vulkan/vulkan_core.h] [--check]

Inputs: the MTLPixelFormat values (Apple metal-cpp, Metal/MTLPixelFormat.hpp), the VkFormat values of vulkan_core.h and
metal/caps/formats-620.70.06.json (icd_caps on the Mac, capture n8). Nothing is guessed: a Metal format with no
VkFormat here is classified and refused by nvg_rules.c with its reason; a VkFormat the driver does not list reads as
features 0 (refused as unsupported). --check regenerates in memory and fails if the committed header differs."""
import argparse
import json
import pathlib
import re
import sys

HERE = pathlib.Path(__file__).resolve().parent

# (MTLPixelFormat name, value, class, VkFormat name or None, block w, block h, bytes per block)
# Classes: plain, bc, astc, etc (ETC2/EAC), pvrtc, depth (depth and/or stencil), apple (formats Metal offers only on
# Apple GPU families that the driver has no format for: RG8 sRGB, extended range XR), yuv (4:2:2 packed). The packed
# 16-bit formats and R8 sRGB are plain: Metal names their components from the least significant bit, Vulkan from the
# most, so B5G6R5 is R5G6B5_PACK16, BGR5A1 is A1R5G5B5, A1BGR5 is R5G5B5A1 and ABGR4 is R4G4B4A4 (same bits).
F = [
    ('A8Unorm', 1, 'plain', None, 1, 1, 1),
    ('R8Unorm', 10, 'plain', 'R8_UNORM', 1, 1, 1),
    ('R8Unorm_sRGB', 11, 'plain', 'R8_SRGB', 1, 1, 1),
    ('R8Snorm', 12, 'plain', 'R8_SNORM', 1, 1, 1),
    ('R8Uint', 13, 'plain', 'R8_UINT', 1, 1, 1),
    ('R8Sint', 14, 'plain', 'R8_SINT', 1, 1, 1),
    ('R16Unorm', 20, 'plain', 'R16_UNORM', 1, 1, 2),
    ('R16Snorm', 22, 'plain', 'R16_SNORM', 1, 1, 2),
    ('R16Uint', 23, 'plain', 'R16_UINT', 1, 1, 2),
    ('R16Sint', 24, 'plain', 'R16_SINT', 1, 1, 2),
    ('R16Float', 25, 'plain', 'R16_SFLOAT', 1, 1, 2),
    ('RG8Unorm', 30, 'plain', 'R8G8_UNORM', 1, 1, 2),
    ('RG8Unorm_sRGB', 31, 'apple', None, 1, 1, 2),
    ('RG8Snorm', 32, 'plain', 'R8G8_SNORM', 1, 1, 2),
    ('RG8Uint', 33, 'plain', 'R8G8_UINT', 1, 1, 2),
    ('RG8Sint', 34, 'plain', 'R8G8_SINT', 1, 1, 2),
    ('B5G6R5Unorm', 40, 'plain', 'R5G6B5_UNORM_PACK16', 1, 1, 2),
    ('A1BGR5Unorm', 41, 'plain', 'R5G5B5A1_UNORM_PACK16', 1, 1, 2),
    ('ABGR4Unorm', 42, 'plain', 'R4G4B4A4_UNORM_PACK16', 1, 1, 2),
    ('BGR5A1Unorm', 43, 'plain', 'A1R5G5B5_UNORM_PACK16', 1, 1, 2),
    ('R32Uint', 53, 'plain', 'R32_UINT', 1, 1, 4),
    ('R32Sint', 54, 'plain', 'R32_SINT', 1, 1, 4),
    ('R32Float', 55, 'plain', 'R32_SFLOAT', 1, 1, 4),
    ('RG16Unorm', 60, 'plain', 'R16G16_UNORM', 1, 1, 4),
    ('RG16Snorm', 62, 'plain', 'R16G16_SNORM', 1, 1, 4),
    ('RG16Uint', 63, 'plain', 'R16G16_UINT', 1, 1, 4),
    ('RG16Sint', 64, 'plain', 'R16G16_SINT', 1, 1, 4),
    ('RG16Float', 65, 'plain', 'R16G16_SFLOAT', 1, 1, 4),
    ('RGBA8Unorm', 70, 'plain', 'R8G8B8A8_UNORM', 1, 1, 4),
    ('RGBA8Unorm_sRGB', 71, 'plain', 'R8G8B8A8_SRGB', 1, 1, 4),
    ('RGBA8Snorm', 72, 'plain', 'R8G8B8A8_SNORM', 1, 1, 4),
    ('RGBA8Uint', 73, 'plain', 'R8G8B8A8_UINT', 1, 1, 4),
    ('RGBA8Sint', 74, 'plain', 'R8G8B8A8_SINT', 1, 1, 4),
    ('BGRA8Unorm', 80, 'plain', 'B8G8R8A8_UNORM', 1, 1, 4),
    ('BGRA8Unorm_sRGB', 81, 'plain', 'B8G8R8A8_SRGB', 1, 1, 4),
    ('RGB10A2Unorm', 90, 'plain', 'A2B10G10R10_UNORM_PACK32', 1, 1, 4),
    ('RGB10A2Uint', 91, 'plain', 'A2B10G10R10_UINT_PACK32', 1, 1, 4),
    ('RG11B10Float', 92, 'plain', 'B10G11R11_UFLOAT_PACK32', 1, 1, 4),
    ('RGB9E5Float', 93, 'plain', 'E5B9G9R9_UFLOAT_PACK32', 1, 1, 4),
    ('BGR10A2Unorm', 94, 'plain', 'A2R10G10B10_UNORM_PACK32', 1, 1, 4),
    ('RG32Uint', 103, 'plain', 'R32G32_UINT', 1, 1, 8),
    ('RG32Sint', 104, 'plain', 'R32G32_SINT', 1, 1, 8),
    ('RG32Float', 105, 'plain', 'R32G32_SFLOAT', 1, 1, 8),
    ('RGBA16Unorm', 110, 'plain', 'R16G16B16A16_UNORM', 1, 1, 8),
    ('RGBA16Snorm', 112, 'plain', 'R16G16B16A16_SNORM', 1, 1, 8),
    ('RGBA16Uint', 113, 'plain', 'R16G16B16A16_UINT', 1, 1, 8),
    ('RGBA16Sint', 114, 'plain', 'R16G16B16A16_SINT', 1, 1, 8),
    ('RGBA16Float', 115, 'plain', 'R16G16B16A16_SFLOAT', 1, 1, 8),
    ('RGBA32Uint', 123, 'plain', 'R32G32B32A32_UINT', 1, 1, 16),
    ('RGBA32Sint', 124, 'plain', 'R32G32B32A32_SINT', 1, 1, 16),
    ('RGBA32Float', 125, 'plain', 'R32G32B32A32_SFLOAT', 1, 1, 16),
    ('BC1_RGBA', 130, 'bc', 'BC1_RGBA_UNORM_BLOCK', 4, 4, 8),
    ('BC1_RGBA_sRGB', 131, 'bc', 'BC1_RGBA_SRGB_BLOCK', 4, 4, 8),
    ('BC2_RGBA', 132, 'bc', 'BC2_UNORM_BLOCK', 4, 4, 16),
    ('BC2_RGBA_sRGB', 133, 'bc', 'BC2_SRGB_BLOCK', 4, 4, 16),
    ('BC3_RGBA', 134, 'bc', 'BC3_UNORM_BLOCK', 4, 4, 16),
    ('BC3_RGBA_sRGB', 135, 'bc', 'BC3_SRGB_BLOCK', 4, 4, 16),
    ('BC4_RUnorm', 140, 'bc', 'BC4_UNORM_BLOCK', 4, 4, 8),
    ('BC4_RSnorm', 141, 'bc', 'BC4_SNORM_BLOCK', 4, 4, 8),
    ('BC5_RGUnorm', 142, 'bc', 'BC5_UNORM_BLOCK', 4, 4, 16),
    ('BC5_RGSnorm', 143, 'bc', 'BC5_SNORM_BLOCK', 4, 4, 16),
    ('BC6H_RGBFloat', 150, 'bc', 'BC6H_SFLOAT_BLOCK', 4, 4, 16),
    ('BC6H_RGBUfloat', 151, 'bc', 'BC6H_UFLOAT_BLOCK', 4, 4, 16),
    ('BC7_RGBAUnorm', 152, 'bc', 'BC7_UNORM_BLOCK', 4, 4, 16),
    ('BC7_RGBAUnorm_sRGB', 153, 'bc', 'BC7_SRGB_BLOCK', 4, 4, 16),
] + [(f'PVRTC_{n}', v, 'pvrtc', None, w, 4, 8) for n, v, w in (
    ('RGB_2BPP', 160, 8), ('RGB_2BPP_sRGB', 161, 8), ('RGB_4BPP', 162, 4), ('RGB_4BPP_sRGB', 163, 4),
    ('RGBA_2BPP', 164, 8), ('RGBA_2BPP_sRGB', 165, 8), ('RGBA_4BPP', 166, 4), ('RGBA_4BPP_sRGB', 167, 4))] + [
    (n, v, 'etc', None, 4, 4, b) for n, v, b in (
        ('EAC_R11Unorm', 170, 8), ('EAC_R11Snorm', 172, 8), ('EAC_RG11Unorm', 174, 16), ('EAC_RG11Snorm', 176, 16),
        ('EAC_RGBA8', 178, 16), ('EAC_RGBA8_sRGB', 179, 16), ('ETC2_RGB8', 180, 8), ('ETC2_RGB8_sRGB', 181, 8),
        ('ETC2_RGB8A1', 182, 8), ('ETC2_RGB8A1_sRGB', 183, 8))]
ASTC = ((4, 4), (5, 4), (5, 5), (6, 5), (6, 6), (8, 5), (8, 6), (8, 8), (10, 5), (10, 6), (10, 8), (10, 10), (12, 10), (12, 12))
for base, kind in ((186, 'sRGB'), (204, 'LDR'), (222, 'HDR')):
    # MTLPixelFormat.hpp leaves a gap after 6x6 (191, 209, 227 are unused) and HDR starts at 222.
    for i, (w, h) in enumerate(ASTC):
        F.append((f'ASTC_{w}x{h}_{kind}', base + i + (1 if i >= 5 else 0), 'astc', None, w, h, 16))
F += [
    ('GBGR422', 240, 'yuv', None, 2, 1, 4),
    ('BGRG422', 241, 'yuv', None, 2, 1, 4),
    ('Depth16Unorm', 250, 'depth', 'D16_UNORM', 1, 1, 2),
    ('Depth32Float', 252, 'depth', 'D32_SFLOAT', 1, 1, 4),
    ('Stencil8', 253, 'depth', 'S8_UINT', 1, 1, 1),
    ('Depth24Unorm_Stencil8', 255, 'depth', 'D24_UNORM_S8_UINT', 1, 1, 4),
    ('Depth32Float_Stencil8', 260, 'depth', 'D32_SFLOAT_S8_UINT', 1, 1, 5),
    ('X32_Stencil8', 261, 'depth', 'D32_SFLOAT_S8_UINT', 1, 1, 5),
    ('X24_Stencil8', 262, 'depth', 'D24_UNORM_S8_UINT', 1, 1, 4),
    # Apple's extended range: no Vulkan twin. Kept in a format of the same size that holds the values shaders see (the
    # 64-bit ones in half floats: all of -0.752..1.252 and blendable; the 32-bit ones in 10:10:10:2 unorm: values above 1
    # clamp), as the reference driver does; CoreAnimation renders video and wide-colour layers into them. The bytes are
    # not Apple's XR layout, so CPU access, textures on buffers and IOSurfaces of them stay refused (NVG_FMT_STORED_AS).
    ('BGRA10_XR', 552, 'xr', 'R16G16B16A16_SFLOAT', 1, 1, 8),
    ('BGRA10_XR_sRGB', 553, 'xr', 'R16G16B16A16_SFLOAT', 1, 1, 8),
    ('BGR10_XR', 554, 'xr', 'A2R10G10B10_UNORM_PACK32', 1, 1, 4),
    ('BGR10_XR_sRGB', 555, 'xr', 'A2R10G10B10_UNORM_PACK32', 1, 1, 4),
]
CLASS = {'plain': 'NVG_FMT_PLAIN', 'bc': 'NVG_FMT_BC', 'astc': 'NVG_FMT_ASTC', 'etc': 'NVG_FMT_ETC', 'pvrtc': 'NVG_FMT_PVRTC',
         'depth': 'NVG_FMT_DEPTH', 'apple': 'NVG_FMT_APPLE', 'xr': 'NVG_FMT_PLAIN', 'yuv': 'NVG_FMT_YUV'}


def generate(header):
    vk = {m.group(1): int(m.group(2)) for m in re.finditer(r'\bVK_FORMAT_([A-Z0-9_]+) = (\d+),', open(header).read())}
    meas = json.load(open(HERE.parent / 'caps' / 'formats-620.70.06.json'))['formats']
    values = [f[1] for f in F]
    assert len(set(values)) == len(values), 'duplicate MTLPixelFormat value'
    rows = []
    for name, value, cls, vkname, bw, bh, bpb in sorted(F, key=lambda f: f[1]):
        vkv = vk[vkname] if vkname else 0
        feats = meas.get('VK_FORMAT_' + vkname, [0, 0, 0])[1] if vkname else 0
        flags = [f for f, on in (('NVG_FMT_HAS_DEPTH', name.startswith('Depth')), ('NVG_FMT_HAS_STENCIL', 'Stencil' in name),
                                 ('NVG_FMT_STENCIL_VIEW', name.startswith('X')), ('NVG_FMT_SRGB', 'sRGB' in name),
                                 ('NVG_FMT_STORED_AS', cls == 'xr')) if on]
        ds = '|'.join(flags) or '0'
        rows.append(f'    {{{value:3d}, "{name}", {CLASS[cls]}, {vkv}, {bw}, {bh}, {bpb}, {ds}, 0x{feats:x}u}},'
                    + (f' /* VK_FORMAT_{vkname} */' if vkname else ''))
    return ('/* SPDX-License-Identifier: GPL-3.0-only */\n/* Generated by metal/core/gen_formats.py from MTLPixelFormat.hpp,\n'
            ' * vulkan_core.h and metal/caps/formats-620.70.06.json. Do not edit. */\n'
            '/* mtl, name, class, VkFormat, block w, block h, bytes per block, flags, optimal tiling features */\n'
            + '\n'.join(rows) + '\n')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--vulkan-header', default='/usr/include/vulkan/vulkan_core.h')
    ap.add_argument('--check', action='store_true')
    a = ap.parse_args()
    out = HERE / 'nvg_format_table.h'
    text = generate(a.vulkan_header)
    if a.check:
        ok = out.read_text() == text
        print('FORMAT_TABLE', 'PASS' if ok else 'FAIL: nvg_format_table.h is stale, rerun gen_formats.py')
        return 0 if ok else 1
    out.write_text(text)
    print(f'wrote {out} ({len(F)} formats)')
    return 0


if __name__ == '__main__':
    sys.exit(main())
